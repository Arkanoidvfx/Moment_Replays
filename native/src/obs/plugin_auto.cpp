// Auto scene Game/Desktop and key recording: the parts of the plugin that watch the game.
#include "plugin.h"

#include <obs.hpp>
#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <windows.h>
#include <util/windows/window-helpers.h>
#include <QApplication>
#include <QEvent>
#include <algorithm>
#include <mutex>
#include <unordered_set>

namespace mr {

// ---- black-frame sampler ----
// The brightest channel of a 32x18 downscale of the game capture, read back from the GPU on OBS's graphics thread.
// Each run returns the frame staged by the previous run and stages a new one, so mapping never stalls on the GPU.
struct LumaSampler {
	std::mutex mutex;
	std::string source_uuid;
	std::atomic<int> luma{-1}; // -1: unknown
	gs_texrender_t *texrender = nullptr;
	gs_stagesurf_t *stage = nullptr;
	std::string staged_uuid; // graphics thread only
	unsigned generation = 0, staged_generation = 0;

	static constexpr uint32_t W = 32, H = 18;

	static void sample(void *param)
	{
		auto *self = (LumaSampler *)param;
		std::string uuid;
		unsigned generation;
		{
			std::lock_guard lock(self->mutex);
			uuid = self->source_uuid;
			generation = self->generation;
		}
		obs_source_t *source = uuid.empty() ? nullptr : obs_get_source_by_uuid(uuid.c_str());
		obs_enter_graphics();
		int result = -1;
		if (!uuid.empty() && self->staged_uuid == uuid && self->staged_generation == generation) {
			uint8_t *data = nullptr;
			uint32_t linesize = 0;
			if (gs_stagesurface_map(self->stage, &data, &linesize)) {
				result = max_rgb(data, W, H, (int)linesize);
				gs_stagesurface_unmap(self->stage);
			}
		}
		self->staged_uuid.clear();
		uint32_t width = source ? obs_source_get_width(source) : 0, height = source ? obs_source_get_height(source) : 0;
		if (width && height) {
			if (!self->texrender)
				self->texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
			if (!self->stage)
				self->stage = gs_stagesurface_create(W, H, GS_RGBA);
			gs_texrender_reset(self->texrender);
			if (self->stage && gs_texrender_begin(self->texrender, W, H)) {
				vec4 black;
				vec4_zero(&black);
				gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
				gs_ortho(0.0f, (float)width, 0.0f, (float)height, -100.0f, 100.0f);
				obs_source_video_render(source);
				gs_texrender_end(self->texrender);
				if (gs_texture_t *texture = gs_texrender_get_texture(self->texrender)) {
					gs_stage_texture(self->stage, texture);
					self->staged_uuid = uuid;
					self->staged_generation = generation;
				}
			}
		}
		obs_leave_graphics();
		obs_source_release(source);
		std::lock_guard lock(self->mutex);
		if (self->source_uuid == uuid && self->generation == generation)
			self->luma = result;
	}

	static void destroy(void *param)
	{
		auto *self = (LumaSampler *)param;
		obs_enter_graphics();
		gs_texrender_destroy(self->texrender);
		gs_stagesurface_destroy(self->stage);
		obs_leave_graphics();
		delete self;
	}
};

// ---- auto scene ----

// Only these three fields belong to the automatic target. Keep the user's explicit values,
// including missing fields (OBS defaults and old collections use them).
struct CaptureOptions {
	std::optional<std::string> mode, window;
	std::optional<long long> priority;
	bool operator==(const CaptureOptions &) const = default;

	void merge_edits(const CaptureOptions &before, const CaptureOptions &after)
	{
		if (after.mode != before.mode)
			mode = after.mode;
		if (after.window != before.window)
			window = after.window;
		if (after.priority != before.priority)
			priority = after.priority;
	}

	static CaptureOptions read(obs_data_t *data)
	{
		CaptureOptions out;
		if (obs_data_has_user_value(data, "capture_mode"))
			out.mode = obs_data_get_string(data, "capture_mode");
		if (obs_data_has_user_value(data, "window"))
			out.window = obs_data_get_string(data, "window");
		if (obs_data_has_user_value(data, "priority"))
			out.priority = obs_data_get_int(data, "priority");
		return out;
	}

	void write(obs_data_t *data) const
	{
		auto string_field = [&](const char *key, const std::optional<std::string> &value) {
			if (value)
				obs_data_set_string(data, key, value->c_str());
			else
				obs_data_unset_user_value(data, key);
		};
		string_field("capture_mode", mode);
		string_field("window", window);
		if (priority)
			obs_data_set_int(data, "priority", *priority);
		else
			obs_data_unset_user_value(data, "priority");
	}
};

struct CaptureFollower {
	static constexpr const char *backup_key = "moment-replays.capture-follow";
	CaptureOptions original, live;
	void *window = nullptr;
	unsigned long pid = 0;
	std::string exe;

	explicit CaptureFollower(obs_data_t *data) : original(CaptureOptions::read(data)), live(original) {}

	void remember(obs_source_t *source) const
	{
		OBSDataAutoRelease priv = obs_source_get_private_settings(source);
		if (original == live) {
			obs_data_erase(priv, backup_key);
			return;
		}
		OBSDataAutoRelease backup = obs_data_create(), before = obs_data_create(), applied = obs_data_create();
		original.write(before);
		live.write(applied);
		obs_data_set_obj(backup, "original", before);
		obs_data_set_obj(backup, "applied", applied);
		obs_data_set_obj(priv, backup_key, backup);
	}

	void restore(obs_source_t *source, CaptureRestore restore)
	{
		OBSDataAutoRelease settings = obs_source_get_settings(source);
		auto actual = CaptureOptions::read(settings);
		original.merge_edits(live, actual);
		live = actual;
		if (actual != original) {
			original.write(settings);
			if (restore == CaptureRestore::Live)
				obs_source_update(source, nullptr);
		}
		OBSDataAutoRelease priv = obs_source_get_private_settings(source);
		obs_data_erase(priv, backup_key);
	}

	// A canceled close leaves the running capture on its previous target. Put those
	// values back in the settings object, keeping any edits made since the close request.
	void resume_after_close(obs_source_t *source)
	{
		OBSDataAutoRelease settings = obs_source_get_settings(source);
		auto actual = CaptureOptions::read(settings);
		live.merge_edits(original, actual);
		original = actual;
		if (live != actual)
			live.write(settings);
		remember(source);
	}
};

// Match OBS's window list encoding (title:class:executable).
static std::string window_field(std::string_view input)
{
	std::string out;
	for (char ch : input) {
		if (ch == '#')
			out += "#22";
		else if (ch == ':')
			out += "#3A";
		else
			out += ch;
	}
	return out;
}

// OBS persists private settings alongside the source. Recover a target saved during a
// crash or switched collection even if this build starts with Auto Scene disabled.
void Plugin::recover_capture_settings()
{
	obs_enum_sources([](void *attached, obs_source_t *source) {
		const char *id = obs_source_get_unversioned_id(source);
		if (source == attached || !id || strcmp(id, "game_capture") != 0)
			return true;
		OBSDataAutoRelease priv = obs_source_get_private_settings(source);
		OBSDataAutoRelease backup = obs_data_get_obj(priv, CaptureFollower::backup_key);
		if (!backup)
			return true;
		OBSDataAutoRelease before = obs_data_get_obj(backup, "original"), applied = obs_data_get_obj(backup, "applied");
		if (before && applied) {
			CaptureFollower recovery(before);
			recovery.live = CaptureOptions::read(applied);
			recovery.restore(source, CaptureRestore::Live);
		}
		return true;
	}, auto_source);
}

bool Plugin::eventFilter(QObject *watched, QEvent *event)
{
	// OBS saves the source settings before the shutdown event. Keep the live hook
	// and its audio source intact until OBS accepts or cancels the close.
	if (event->type() == QEvent::Close && capture_follower && !close_requested) {
		close_requested = true;
		capture_follower->restore(auto_source, CaptureRestore::SettingsOnly);
	}
	return QObject::eventFilter(watched, event);
}

static obs_source_t *live_source(const std::string &name)
{
	obs_source_t *source = name.empty() ? nullptr : obs_get_source_by_name(name.c_str());
	if (source && obs_source_removed(source)) {
		obs_source_release(source);
		return nullptr;
	}
	return source;
}

static bool scene_exists(const std::string &name)
{
	obs_source_t *source = live_source(name);
	bool is_scene = source && obs_scene_from_source(source);
	obs_source_release(source);
	return is_scene;
}

static bool is_game_capture(obs_source_t *source)
{
	if (!source || obs_source_removed(source))
		return false;
	const char *id = obs_source_get_unversioned_id(source);
	return id && strcmp(id, "game_capture") == 0;
}

// Follow visible scene items even while Desktop is on air. A shared source may occur through several paths.
struct SceneCaptures {
	obs_scene_t *root;
	bool visible_only;
	std::vector<OBSSource> sources;
	std::unordered_set<obs_scene_t *> visited;

	explicit SceneCaptures(obs_scene_t *root, bool visible_only = true) : root(root), visible_only(visible_only) { collect(root); }

	void collect(obs_scene_t *scene)
	{
		if (scene && visited.insert(scene).second)
			obs_scene_enum_items(scene, visit, this);
	}

	bool contains(obs_source_t *source) const
	{
		return std::any_of(sources.begin(), sources.end(), [source](const OBSSource &item) { return item == source; });
	}

	static bool visit(obs_scene_t *, obs_sceneitem_t *item, void *data)
	{
		auto &captures = *static_cast<SceneCaptures *>(data);
		if (captures.visible_only && !obs_sceneitem_visible(item))
			return true;
		obs_source_t *source = obs_sceneitem_get_source(item);
		if (is_game_capture(source)) {
			if (!captures.contains(source))
				captures.sources.emplace_back(source);
		} else {
			captures.collect(obs_group_or_scene_from_source(source));
		}
		return true;
	}

	OBSSource choose(const Settings &settings, obs_source_t *attached) const
	{
		const bool scoped = settings.auto_scene_source_in_game_scene;
		if (attached && !obs_source_removed(attached) && (!scoped || contains(attached)))
			return attached;

		if (!settings.auto_scene_game_source_uuid.empty()) {
			OBSSourceAutoRelease saved = obs_get_source_by_uuid(settings.auto_scene_game_source_uuid.c_str());
			if (is_game_capture(saved) && (!scoped || contains(saved)))
				return saved.Get();
		}
		for (const auto &source : sources)
			if (settings.auto_scene_game_source == obs_source_get_name(source))
				return source;

		// Old settings stored just a name. Preserve named external captures, but don't let the stock
		// English name in an unrelated scene override visible candidates in the configured Game scene.
		if (!scoped && settings.auto_scene_game_source != DEFAULT_GAME_CAPTURE_NAME) {
			OBSSourceAutoRelease named = live_source(settings.auto_scene_game_source);
			if (is_game_capture(named) && !SceneCaptures(root, false).contains(named))
				return named.Get();
		}
		if (sources.size() == 1)
			return sources.front();
		return nullptr;
	}
};

void Plugin::update_capture_selection(Settings &next, bool explicitly_pick_capture)
{
	if (explicitly_pick_capture || next.auto_scene_game_source != current.auto_scene_game_source) {
		// A manual choice may intentionally watch a capture outside the Game scene.
		OBSSourceAutoRelease source = live_source(next.auto_scene_game_source);
		next.auto_scene_game_source_uuid = is_game_capture(source) ? obs_source_get_uuid(source) : "";
		OBSSourceAutoRelease game = live_source(next.auto_scene_game);
		next.auto_scene_source_in_game_scene = is_game_capture(source) && SceneCaptures(obs_scene_from_source(game), false).contains(source);
		if (next.auto_scene_game_source != current.auto_scene_game_source || next.auto_scene_game_source_uuid != current.auto_scene_game_source_uuid ||
		    next.auto_scene_source_in_game_scene != current.auto_scene_source_in_game_scene)
			auto_scene_detach();
	} else if (next.auto_scene_game != current.auto_scene_game && next.auto_scene_source_in_game_scene) {
		next.auto_scene_game_source_uuid.clear();
		auto_scene_detach();
	}
}

void Plugin::set_auto_state(AutoSceneState state, const std::string &log_text)
{
	if (log_text != auto_log) {
		auto_log = log_text;
		logf("Auto scene: {}", log_text);
	}
	if (state != auto_state) {
		auto_state = state;
		emit state_changed();
	}
}

std::string Plugin::auto_scene_detail() const
{
	if (auto_state == AutoSceneState::OtherObs)
		return other_obs.value_or("");
	if (machine && machine->hooked_exe)
		return *machine->hooked_exe;
	return "";
}

void Plugin::capture_hooked(void *data, calldata_t *cd)
{
	auto *self = (Plugin *)data;
	auto *source = (obs_source_t *)calldata_ptr(cd, "source");
	const char *exe = calldata_string(cd, "executable");
	std::string name = exe_basename(exe ? exe : "");
	QMetaObject::invokeMethod(
		self,
		[self, source, name] {
			if (self->auto_source != source || !self->machine || !self->capture_follower ||
			    name.empty() || self->capture_follower->exe != name)
				return;
			self->machine->hooked_exe = name;
			self->push_key_config();
			emit self->state_changed();
		},
		Qt::QueuedConnection);
}

void Plugin::capture_unhooked(void *data, calldata_t *cd)
{
	auto *self = (Plugin *)data;
	auto *source = (obs_source_t *)calldata_ptr(cd, "source");
	QMetaObject::invokeMethod(
		self,
		[self, source] {
			if (self->auto_source != source || !self->machine)
				return;
			self->machine->hooked_exe.reset();
			self->push_key_config();
			emit self->state_changed();
		},
		Qt::QueuedConnection);
}

// Takes the game capture: a reference, its hooked/unhooked signals, and a "showing" reference so that it keeps
// hooking while the Desktop scene is on air.
void Plugin::auto_scene_attach(obs_source_t *source)
{
	auto_source = obs_source_get_ref(source);
	machine.emplace();
	OBSDataAutoRelease settings = obs_source_get_settings(source);
	capture_follower = std::make_shared<CaptureFollower>(settings);
	signal_handler_t *handler = obs_source_get_signal_handler(source);
	signal_handler_connect(handler, "hooked", capture_hooked, this);
	signal_handler_connect(handler, "unhooked", capture_unhooked, this);
	obs_source_inc_showing(source);
	showing_held = true;
	rehook_phase.clear();
	if (!luma)
		luma = new LumaSampler();
	{
		std::lock_guard lock(luma->mutex);
		luma->source_uuid = obs_source_get_uuid(source);
	}
	push_key_config();
}

void Plugin::auto_scene_detach(CaptureRestore restore)
{
	if (obs_source_t *source = auto_source) {
		if (close_requested && restore == CaptureRestore::Live)
			capture_follower->resume_after_close(source);
		close_requested = false;
		capture_follower->restore(source, restore);
		capture_follower.reset();
		auto_source = nullptr;
		machine.reset();
		black_guard.observe(now_mono(), std::nullopt);
		signal_handler_t *handler = obs_source_get_signal_handler(source);
		signal_handler_disconnect(handler, "hooked", capture_hooked, this);
		signal_handler_disconnect(handler, "unhooked", capture_unhooked, this);
		if (showing_held) // not held in the middle of a rehook
			obs_source_dec_showing(source);
		showing_held = false;
		rehook_phase.clear();
		if (luma) {
			std::lock_guard lock(luma->mutex);
			luma->source_uuid.clear();
			luma->luma = -1;
		}
		obs_source_release(source);
		push_key_config();
	}
	if (closing && luma) {
		// OBS's graphics thread still runs during the exit event: it frees the GPU objects after any queued sample.
		obs_queue_task(OBS_TASK_GRAPHICS, LumaSampler::destroy, luma, false);
		luma = nullptr;
	}
}

bool Plugin::follow_foreground_game(const std::string &exe_path)
{
	auto &follow = *capture_follower;
	OBSDataAutoRelease settings = obs_source_get_settings(auto_source);
	const CaptureOptions actual = CaptureOptions::read(settings);
	follow.original.merge_edits(follow.live, actual);
	void *hwnd = foreground_window();
	unsigned long pid = window_pid(hwnd);
	const std::string exe = exe_basename(exe_path);
	bool game = false;
	std::optional<WindowGeometry> geometry;
	if (pid && pid == cached_pid && pid != GetCurrentProcessId() && !exe.empty() &&
	    IsWindowVisible(static_cast<HWND>(hwnd)))
		geometry = window_geometry(hwnd);
	if (geometry) {
		game = is_capture_game_window(*geometry, exe_path, rules);
		// The owner's choices win: a game set to keep Desktop, a game auto scene missed (Never switch for is
		// app_other_names, which is_capture_game_window already leaves out).
		const std::string stem = casefold(exe_stem(exe)), app = casefold(rules.app_clip_name(exe_path));
		const bool keep_desktop = game_scene_for(exe_path, "") == current.auto_scene_desktop;
		bool added = std::any_of(current.auto_scene_games.begin(), current.auto_scene_games.end(),
					 [&](const std::string &name) { return casefold(name) == stem || casefold(name) == app; });
		if (keep_desktop)
			game = false;
		else if (!game && added && !is_never_recorded_app(stem) && !rules.other_names.contains(stem) &&
		    !is_shell_window_class(geometry->window_class))
			game = true;
		// An explicit window selected by the user also identifies nonstandard game engines.
		if (!game && follow.original.mode == "window" && follow.original.window) {
			const auto stem = casefold(exe_stem(exe));
			game = !is_never_recorded_app(stem) && !rules.other_names.contains(stem) &&
			       !rules.other_names.contains(casefold(rules.app_clip_name(exe_path))) &&
			       !is_shell_window_class(geometry->window_class) &&
			       casefold(*follow.original.window).ends_with(":" + casefold(window_field(geometry->window_class)) +
									   ":" + casefold(window_field(exe)));
		}
	}
	// Stay on the last game across Alt+Tab. Window matching by executable cannot
	// attach this source to some other program just because it has become fullscreen.
	bool changed = game && (hwnd != follow.window || pid != follow.pid || follow.exe != exe);
	CaptureOptions wanted{"window", follow.window ? follow.live.window.value_or("") : "", WINDOW_PRIORITY_EXE};
	if (changed) {
		wchar_t title[1024]{};
		GetWindowTextW(static_cast<HWND>(hwnd), title, ARRAYSIZE(title));
		if (hwnd != foreground_window() || window_pid(hwnd) != pid)
			return false;
		// OBS compares list values byte-for-byte in its properties panel; keep the
		// executable's display case even though hook identity is case-insensitive.
		wanted.window = window_field(narrow(title)) + ":" + window_field(geometry->window_class) + ":" +
				window_field(path_u8(u8path(exe_path).filename()));
		follow.window = hwnd;
		follow.pid = pid;
		follow.exe = exe;
		logf("Auto capture: '{}' follows foreground game '{}'.", obs_source_get_name(auto_source), exe);
	}
	if (actual != wanted || follow.live != wanted) {
		follow.live = wanted;
		follow.remember(auto_source);
	}
	if (actual != wanted) {
		wanted.write(settings);
		obs_source_update(auto_source, nullptr);
	}
	if (changed) {
		// Capture updates are deferred to OBS's graphics thread. Never show frames
		// from the old target based on a stale hook signal or staged luma sample.
		machine->hooked_exe.reset();
		black_guard.observe(now_mono(), std::nullopt);
		rehook_phase.clear();
		if (!showing_held) {
			obs_source_inc_showing(auto_source);
			showing_held = true;
		}
		if (luma) {
			std::lock_guard lock(luma->mutex);
			++luma->generation;
			luma->luma = -1;
		}
		// The capture might already be on this exact game, especially when attached
		// to an existing specific-window source. In that case no new hook signal fires.
		calldata_t cd{};
		if (proc_handler_call(obs_source_get_proc_handler(auto_source), "get_hooked", &cd) &&
		    calldata_bool(&cd, "hooked")) {
			const char *hooked = calldata_string(&cd, "executable");
			if (hooked && exe_basename(hooked) == exe)
				machine->hooked_exe = exe;
		}
		calldata_free(&cd);
		push_key_config();
	}
	return game;
}

void Plugin::switch_scene(const std::string &name)
{
	obs_source_t *scene = live_source(name);
	if (!scene) {
		logf("Auto scene: scene '{}' not found.", name);
		return;
	}
	obs_frontend_set_current_scene(scene);
	obs_source_release(scene);
	logf("Auto scene: switched to '{}'.", name);
}

// First step of every tick: is auto scene active, and attach or detach the game capture. Returns
// {game scene, desktop scene, source name} when switching should run.
std::optional<std::array<std::string, 3>> Plugin::auto_scene_prepare(const std::string &scene)
{
	if (close_requested) {
		if (QApplication::activeModalWidget())
			return std::nullopt;
		capture_follower->resume_after_close(auto_source);
		close_requested = false;
	}
	if (auto_blocked || !current.auto_scene_enabled) {
		auto_scene_detach();
		set_auto_state(AutoSceneState::Off, "off");
		return std::nullopt;
	}
	const std::string &game = current.auto_scene_game, &desktop = current.auto_scene_desktop;
	OBSSourceAutoRelease game_source = live_source(game);
	obs_scene_t *game_scene = obs_scene_from_source(game_source);
	if (game == desktop || !game_scene || !scene_exists(desktop)) {
		auto_scene_detach();
		set_auto_state(AutoSceneState::WaitingScenes, std::format("waiting for scenes '{}' and '{}'", game, desktop));
		return std::nullopt;
	}

	double now = now_mono();
	bool fresh = other_obs_answered_at && now - *other_obs_answered_at < 2 * OTHER_OBS_CHECK_S;
	request_other_obs_scan(now);
	// Only one OBS can hold a game's hook: while another OBS runs, let go of the capture (it unhooks once nothing
	// shows it) and stay off the Game scene.
	if (other_obs) {
		auto_scene_detach();
		other_obs_paused = true;
		set_auto_state(AutoSceneState::OtherObs,
			       std::format("another OBS is running ({}); game capture paused so its game hook is left alone", *other_obs));
		if (scene == game)
			switch_scene(desktop);
		return std::nullopt;
	}
	// Never attach on a stale "no other OBS". A capture that is attached stays: a late answer (a busy PC while a game
	// starts) used to let go of it and take it again, and every such re-hook of a running game can hang OBS's
	// graphics device.
	if (!fresh && !auto_source) {
		auto_scene_detach();
		set_auto_state(AutoSceneState::Checking, "checking whether another OBS is running");
		return std::nullopt;
	}
	if (other_obs_paused) {
		other_obs_paused = false;
		log_line("Auto scene: no other OBS is running any more; resuming game capture.");
	}

	SceneCaptures captures(game_scene);
	OBSSource selected = captures.choose(current, auto_source);
	if (auto_source != selected.Get()) {
		auto_scene_detach();
		if (selected)
			auto_scene_attach(selected);
	}
	if (!selected) {
		if (captures.sources.size() > 1)
			set_auto_state(AutoSceneState::AmbiguousSource,
				       std::format("multiple visible game capture sources in '{}'; choose a source in Moments", game));
		else
			set_auto_state(AutoSceneState::WaitingSource, std::format("waiting for game capture source '{}'", current.auto_scene_game_source));
		return std::nullopt;
	}
	const std::string source_name = obs_source_get_name(selected);
	const char *uuid = obs_source_get_uuid(selected);
	const bool in_scene = captures.contains(selected);
	if (current.auto_scene_game_source != source_name || current.auto_scene_game_source_uuid != uuid ||
	    current.auto_scene_source_in_game_scene != in_scene) {
		current.auto_scene_game_source = source_name;
		current.auto_scene_game_source_uuid = uuid;
		current.auto_scene_source_in_game_scene = in_scene;
		save();
		emit state_changed();
	}
	set_auto_state(AutoSceneState::On, std::format("on ('{}' / '{}', source '{}')", game, desktop, source_name));
	return std::array<std::string, 3>{game, desktop, source_name};
}

// One-shot rehook after a black fallback: once Desktop is on air, drop our showing reference for one tick (the
// game capture unhooks when nothing shows it), then take it again (it re-hooks). True while a step ran.
bool Plugin::run_rehook_step(const std::string &scene, const std::string &desktop_scene)
{
	if (rehook_phase.empty() || !auto_source)
		return false;
	if (rehook_phase == "pending") {
		if (scene != desktop_scene)
			return false; // the Game scene would keep the capture showing
		if (showing_held) {
			obs_source_dec_showing(auto_source);
			showing_held = false;
		}
		rehook_phase = "released";
		log_line("Auto scene: re-hooking the game capture once.");
		return true;
	}
	if (!showing_held) {
		obs_source_inc_showing(auto_source);
		showing_held = true;
	}
	rehook_phase.clear();
	return true;
}

void Plugin::auto_scene_switching(const std::string &exe_path, const std::string &scene, const std::array<std::string, 3> &names)
{
	auto &[game, desktop, source_name] = names;
	if (!machine)
		return;
	double now = now_mono();
	const bool fg_is_game = follow_foreground_game(exe_path);
	if (run_rehook_step(scene, desktop))
		return;
	std::optional<int> sample;
	if (machine->hooked_exe && luma) {
		int value = luma->luma.load();
		if (value >= 0)
			sample = value;
		obs_queue_task(OBS_TASK_GRAPHICS, LumaSampler::sample, luma, false);
	}
	black_guard.observe(now, sample);

	std::string fg_exe = exe_basename(exe_path);

	auto &hooked = machine->hooked_exe;
	std::string process = hooked && *hooked != HOOKED_EXE_UNKNOWN ? *hooked : fg_exe;
	machine->debounce_s = current.auto_scene_back_ms / 1000.0;
	// A game may have a scene of its own; the main Game scene and those count as "on the game".
	const std::string target = game_scene_for(process, game);
	const bool on_game = scene == game || scene == target || scene_is_game_scene(scene);
	if (on_game && hooked && current.auto_scene_black_fix && black_guard.should_fall_back(now)) {
		if (black_guard.fall_back(now, process))
			rehook_phase = "pending";
		logf("Auto scene: '{}' shows only black frames for {}; showing '{}' and keeping it off '{}' for {:.0f}s.", source_name,
		     process.empty() ? "the game" : process, desktop, game, black_guard.cooldown_s);
		switch_scene(desktop);
		return;
	}
	const bool allowed = !current.auto_scene_black_fix || black_guard.can_show_game(now, process);
	if (auto decision = machine->decide(now, on_game ? target : scene, fg_exe, fg_is_game, target, desktop, allowed)) {
		if (*decision == target) {
			switched_for = process;
			if (hooked && *hooked != HOOKED_EXE_UNKNOWN)
				remember_game(exe_path);
		}
		switch_scene(*decision);
	} else if (on_game && scene != target && hooked && !machine->lost_since) {
		switch_scene(target); // another game came to the front: its own scene
	}
}

std::string Plugin::game_scene_for(const std::string &exe, const std::string &fallback) const
{
	const std::string stem = casefold(exe_stem(exe));
	for (auto &rule : current.auto_scene_game_scenes) {
		size_t at = rule.find('>');
		if (at == std::string::npos || casefold(trim(rule.substr(0, at))) != stem)
			continue;
		std::string scene = trim(rule.substr(at + 1));
		OBSSourceAutoRelease source = live_source(scene);
		return source ? scene : fallback;
	}
	return fallback;
}

// ---- keys ----

std::vector<SaveKeyBinding> Plugin::read_save_key_bindings() const
{
	// The keys bound to OBS's own "Save Replay", as OBS holds them right now.
	std::vector<SaveKeyBinding> out;
	obs_enum_hotkey_bindings(
		[](void *data, size_t, obs_hotkey_binding_t *binding) {
			const char *name = obs_hotkey_get_name(obs_hotkey_binding_get_hotkey(binding));
			if (!name || (strcmp(name, "OBSBasic.SaveReplayBuffer") && strcmp(name, "ReplayBuffer.Save")))
				return true;
			obs_key_combination_t combo = obs_hotkey_binding_get_key_combination(binding);
			if (int vk = obs_key_to_virtual_key(combo.key))
				((std::vector<SaveKeyBinding> *)data)
					->push_back({vk, (combo.modifiers & INTERACT_SHIFT_KEY) != 0, (combo.modifiers & INTERACT_CONTROL_KEY) != 0,
						     (combo.modifiers & INTERACT_ALT_KEY) != 0, (combo.modifiers & INTERACT_COMMAND_KEY) != 0});
			return true;
		},
		&out);
	return out;
}

void Plugin::push_key_config()
{
	if (!recorder)
		return;
	KeyConfig config;
	config.record_inputs = current.record_inputs;
	config.save_bindings = read_save_key_bindings();
	config.buffer_active = buffer_active;
	config.buffer_max_time = buffer_max_time;
	config.recording_active = recording_active;
	config.recording_started_at = recording_started_at;
	config.rules = rules;
	if (machine)
		config.hooked_exe = machine->hooked_exe;
	recorder->set_config(std::move(config));
}

// The key thread runs with the replay buffer (it also times OBS's Save Replay key), and with a recording when
// key recording is on.
void Plugin::sync_keys()
{
	bool wanted = !closing && !paused && (buffer_active || (recording_active && current.record_inputs));
	if (wanted && !recorder) {
		auto front = std::make_shared<GameInFront>(WindowProbe{});
		recorder = std::make_unique<KeyRecorder>([front](const KeyConfig &config) { return (*front)(config); },
							 [](int vk) { return GetAsyncKeyState(vk); });
		push_key_config();
		recorder->start();
	} else if (!wanted && recorder) {
		recorder->stop();
		recorder.reset();
	} else {
		push_key_config();
	}
}

std::vector<std::string> Plugin::scene_names() const
{
	std::vector<std::string> out;
	char **names = obs_frontend_get_scene_names();
	for (char **name = names; name && *name; name++)
		out.emplace_back(*name);
	bfree(names);
	return out;
}

std::vector<std::string> Plugin::game_capture_names() const
{
	std::vector<std::string> out;
	obs_enum_sources(
		[](void *data, obs_source_t *source) {
			const char *id = obs_source_get_unversioned_id(source);
			if (id && !strcmp(id, "game_capture"))
				((std::vector<std::string> *)data)->emplace_back(obs_source_get_name(source));
			return true;
		},
		&out);
	return out;
}

} // namespace mr
