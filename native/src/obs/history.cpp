// What the window shows about the past: the last clips (kept across OBS restarts, with a small picture of the moment
// each was saved), the games auto scene has switched for, the scene changes of the last hour, and live pictures of
// the Game and Desktop scenes.
#include "plugin.h"
#include "core/util.h"

#include <graphics/graphics.h>
#include <graphics/vec4.h>

#include <QImage>
#include <QTimer>

#include <windows.h>

namespace mr {

static constexpr size_t HISTORY_CLIPS = 30;
static constexpr const char *HISTORY_FILE = "Moment_Replays.history.json";

// Renders a source (or the program, for an empty uuid) into a small picture on OBS's graphics thread. Staging and
// reading happen on two passes so the GPU is never waited on: call `pass` twice, a frame or more apart.
struct FrameGrab {
	std::mutex mutex;
	std::string uuid;
	uint32_t width, height;
	gs_texrender_t *texrender = nullptr;
	gs_stagesurf_t *stage = nullptr;
	bool staged = false; // graphics thread only
	QImage image;        // under mutex

	FrameGrab(uint32_t w, uint32_t h) : width(w), height(h) {}

	static void pass(void *param)
	{
		auto *self = (FrameGrab *)param;
		std::string target;
		{
			std::lock_guard lock(self->mutex);
			target = self->uuid;
		}
		obs_source_t *source = target.empty() ? obs_get_output_source(0) : obs_get_source_by_uuid(target.c_str());
		obs_enter_graphics();
		if (self->staged) {
			uint8_t *data = nullptr;
			uint32_t linesize = 0;
			if (gs_stagesurface_map(self->stage, &data, &linesize)) {
				QImage copy = QImage(data, (int)self->width, (int)self->height, (int)linesize, QImage::Format_RGBA8888)
						      .convertToFormat(QImage::Format_RGB32);
				gs_stagesurface_unmap(self->stage);
				std::lock_guard lock(self->mutex);
				self->image = copy;
			}
			self->staged = false;
		}
		uint32_t source_w = source ? obs_source_get_width(source) : 0, source_h = source ? obs_source_get_height(source) : 0;
		if (source_w && source_h) {
			if (!self->texrender)
				self->texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
			if (!self->stage)
				self->stage = gs_stagesurface_create(self->width, self->height, GS_RGBA);
			gs_texrender_reset(self->texrender);
			if (self->stage && gs_texrender_begin(self->texrender, self->width, self->height)) {
				vec4 black;
				vec4_zero(&black);
				gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
				// cover: fill the picture, cropping the longer side
				float scale = std::max((float)self->width / source_w, (float)self->height / source_h);
				float view_w = self->width / scale, view_h = self->height / scale;
				float left = (source_w - view_w) / 2, top = (source_h - view_h) / 2;
				gs_ortho(left, left + view_w, top, top + view_h, -100.0f, 100.0f);
				obs_source_video_render(source);
				gs_texrender_end(self->texrender);
				if (gs_texture_t *texture = gs_texrender_get_texture(self->texrender)) {
					gs_stage_texture(self->stage, texture);
					self->staged = true;
				}
			}
		}
		obs_leave_graphics();
		obs_source_release(source);
	}

	static void destroy(void *param)
	{
		auto *self = (FrameGrab *)param;
		obs_enter_graphics();
		gs_texrender_destroy(self->texrender);
		gs_stagesurface_destroy(self->stage);
		obs_leave_graphics();
		delete self;
	}

	QImage take()
	{
		std::lock_guard lock(mutex);
		return image;
	}
};

static json clip_json(const LastClip &clip)
{
	return {{"path", clip.path},	   {"saved_at", clip.saved_at}, {"duration", clip.duration}, {"marks", clip.marks},
		{"mark_times", clip.mark_times}, {"keys", clip.keys},	   {"info", clip.info == "..." ? "" : clip.info},
		{"short", clip.short_clip},	   {"preview", clip.preview},   {"bytes", clip.bytes}};
}

static LastClip clip_from(const json &item)
{
	LastClip clip;
	clip.path = item.value("path", "");
	clip.saved_at = item.value("saved_at", 0.0);
	clip.duration = item.value("duration", 0.0);
	clip.marks = item.value("marks", 0);
	clip.keys = item.value("keys", false);
	clip.info = item.value("info", "");
	clip.short_clip = item.value("short", false);
	clip.preview = item.value("preview", "");
	clip.bytes = item.value("bytes", (uint64_t)0);
	if (auto times = item.find("mark_times"); times != item.end() && times->is_array())
		for (auto &time : *times)
			if (time.is_number())
				clip.mark_times.push_back(time.get<double>());
	return clip;
}

fs::path Plugin::history_path() const
{
	return own_settings_path.parent_path() / HISTORY_FILE;
}

void Plugin::load_history()
{
	auto text = read_file(history_path());
	json payload = text ? json::parse(*text, nullptr, false) : json();
	if (!payload.is_object())
		return;
	if (auto clips = payload.find("clips"); clips != payload.end() && clips->is_array())
		for (auto &item : *clips)
			if (item.is_object() && !item.value("path", "").empty())
				history.push_back(clip_from(item));
	if (auto games = payload.find("games"); games != payload.end() && games->is_array())
		for (auto &item : *games)
			if (item.is_object() && !item.value("exe", "").empty())
				seen_games.push_back({item.value("exe", ""), item.value("seen", 0.0)});
}

void Plugin::save_history()
{
	json clips = json::array(), games = json::array();
	for (auto &clip : history)
		clips.push_back(clip_json(clip));
	for (auto &game : seen_games)
		games.push_back({{"exe", game.exe}, {"seen", game.seen}});
	try {
		write_file_atomic(history_path(), json{{"clips", clips}, {"games", games}}.dump() + "\n");
	} catch (const std::exception &error) {
		logf("The clip history could not be saved: {}", error.what());
	}
}

// A new clip goes to the front; an older entry for the same file (a short clip trimmed in place) is replaced.
void Plugin::remember_clip(const LastClip &clip)
{
	std::erase_if(history, [&](const LastClip &old) { return old.path == clip.path; });
	history.push_front(clip);
	std::error_code error;
	while (history.size() > HISTORY_CLIPS) {
		if (!history.back().preview.empty())
			fs::remove(u8path(history.back().preview), error);
		history.pop_back();
	}
	save_history();
	grab_preview(clip.path);
}

void Plugin::update_remembered(const LastClip &clip)
{
	for (auto &old : history)
		if (old.path == clip.path) {
			std::string preview = old.preview;
			old = clip;
			old.preview = preview;
			save_history();
			return;
		}
}

// The program at the moment of the save, as a ~10 KB JPEG in the plugin's config folder.
void Plugin::grab_preview(const std::string &clip_path)
{
	if (!program_grab)
		program_grab = new FrameGrab(224, 126);
	obs_queue_task(OBS_TASK_GRAPHICS, FrameGrab::pass, program_grab, false);
	QTimer::singleShot(120, this, [this, clip_path] {
		if (closing)
			return;
		obs_queue_task(OBS_TASK_GRAPHICS, FrameGrab::pass, program_grab, true);
		QImage image = program_grab->take();
		if (image.isNull())
			return;
		fs::path folder = own_settings_path.parent_path() / "previews";
		std::error_code error;
		fs::create_directories(folder, error);
		fs::path file = folder / (std::to_string(std::hash<std::string>{}(clip_path)) + ".jpg");
		if (!image.save(QString::fromStdWString(file.wstring()), "JPG", 80))
			return;
		for (auto &clip : history)
			if (clip.path == clip_path)
				clip.preview = path_u8(file);
		save_history();
		emit state_changed();
	});
}

std::vector<LastClip> Plugin::recent_clips(size_t count) const
{
	std::vector<LastClip> clips;
	std::error_code error;
	for (auto &clip : history) {
		if (clips.size() >= count)
			break;
		if (fs::exists(u8path(clip.path), error))
			clips.push_back(clip);
	}
	return clips;
}

// ---- auto scene: games, the last hour, live pictures ----

void Plugin::remember_game(const std::string &exe_path, bool played)
{
	if (exe_path.empty())
		return;
	std::erase_if(seen_games, [&](const SeenGame &game) { return casefold(game.exe) == casefold(exe_path); });
	seen_games.insert(seen_games.begin(), {exe_path, played ? now_wall() : 0.0});
	if (seen_games.size() > 40)
		seen_games.resize(40);
	save_history();
}

void Plugin::forget_game(const std::string &exe_path)
{
	std::erase_if(seen_games, [&](const SeenGame &game) { return casefold(game.exe) == casefold(exe_path); });
	save_history();
	emit state_changed();
}

void Plugin::note_scene(const std::string &scene)
{
	double now = now_wall();
	int kind = scene == current.auto_scene_desktop ? 0 : scene == current.auto_scene_game || scene_is_game_scene(scene) ? 1 : 2;
	if (scene_log.empty() || scene_log.back().kind != kind)
		scene_log.push_back({now, kind});
	while (scene_log.size() > 1 && scene_log[1].at < now - 3600)
		scene_log.pop_front();
}

bool Plugin::scene_is_game_scene(const std::string &scene) const
{
	for (auto &rule : current.auto_scene_game_scenes) {
		size_t at = rule.find('>');
		if (at != std::string::npos && trim(rule.substr(at + 1)) == scene)
			return true;
	}
	return false;
}

static void collect_captures(obs_scene_t *scene, std::vector<CaptureSource> &out, int depth)
{
	if (!scene || depth > 8)
		return;
	struct Walk {
		std::vector<CaptureSource> *out;
		int depth;
	} walk{&out, depth};
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *param) {
			auto *walk = (Walk *)param;
			obs_source_t *source = obs_sceneitem_get_source(item);
			const char *id = obs_source_get_unversioned_id(source);
			std::string kind = id ? id : "";
			if (kind == "game_capture" || kind == "monitor_capture" || kind == "window_capture") {
				std::string name = obs_source_get_name(source);
				if (std::none_of(walk->out->begin(), walk->out->end(), [&](auto &found) { return found.name == name; }))
					walk->out->push_back({name, kind});
			} else if (obs_scene_t *nested = obs_scene_from_source(source)) {
				collect_captures(nested, *walk->out, walk->depth + 1);
			} else if (obs_scene_t *group = obs_group_from_source(source)) {
				collect_captures(group, *walk->out, walk->depth + 1);
			}
			return true;
		},
		&walk);
}

std::vector<CaptureSource> Plugin::capture_sources(const std::string &scene) const
{
	std::vector<CaptureSource> out;
	obs_source_t *source = obs_get_source_by_name(scene.c_str());
	collect_captures(obs_scene_from_source(source), out, 0);
	obs_source_release(source);
	std::stable_partition(out.begin(), out.end(), [](auto &capture) { return capture.kind == "game_capture"; });
	return out;
}

std::vector<std::string> Plugin::scenes_with_capture() const
{
	std::vector<std::string> out;
	for (auto &scene : scene_names())
		for (auto &capture : capture_sources(scene))
			if (capture.name == current.auto_scene_game_source) {
				out.push_back(scene);
				break;
			}
	return out;
}

QImage Plugin::scene_picture(int slot, const std::string &scene)
{
	if (slot < 0 || slot > 1)
		return {};
	FrameGrab *&grab = scene_grabs[slot];
	if (!grab)
		grab = new FrameGrab(320, 180);
	obs_source_t *source = obs_get_source_by_name(scene.c_str());
	std::string uuid = source ? obs_source_get_uuid(source) : "";
	obs_source_release(source);
	{
		std::lock_guard lock(grab->mutex);
		if (grab->uuid != uuid)
			grab->image = {};
		grab->uuid = uuid;
	}
	if (uuid.empty())
		return {};
	obs_queue_task(OBS_TASK_GRAPHICS, FrameGrab::pass, grab, false);
	return grab->take();
}

void Plugin::release_grabs()
{
	for (FrameGrab *&grab : scene_grabs) {
		if (grab)
			obs_queue_task(OBS_TASK_GRAPHICS, FrameGrab::destroy, grab, false);
		grab = nullptr;
	}
	if (program_grab)
		obs_queue_task(OBS_TASK_GRAPHICS, FrameGrab::destroy, program_grab, false);
	program_grab = nullptr;
}

// Visible, titled top-level windows of other programs, one per program: where a missed game is picked from.
std::vector<OpenWindow> Plugin::open_windows() const
{
	struct Found {
		std::vector<OpenWindow> list;
		unsigned long own;
	} found{{}, GetCurrentProcessId()};
	EnumWindows(
		[](HWND hwnd, LPARAM param) -> BOOL {
			auto *found = (Found *)param;
			if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) || (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
				return TRUE;
			wchar_t title[512]{};
			if (!GetWindowTextW(hwnd, title, ARRAYSIZE(title)))
				return TRUE;
			unsigned long pid = window_pid(hwnd);
			if (!pid || pid == found->own)
				return TRUE;
			auto path = process_image_path(pid);
			auto geometry = window_geometry(hwnd);
			if (!path || (geometry && is_shell_window_class(geometry->window_class)))
				return TRUE;
			for (auto &item : found->list)
				if (casefold(item.exe) == casefold(*path))
					return TRUE;
			found->list.push_back({*path, narrow(title)});
			return TRUE;
		},
		(LPARAM)&found);
	return found.list;
}

} // namespace mr
