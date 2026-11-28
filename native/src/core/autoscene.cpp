#include "autoscene.h"
#include "keys.h"

#include <algorithm>

namespace mr {

static constexpr unsigned long STYLE_MAXIMIZE = 0x01000000, STYLE_BORDER = 0x00800000;

bool is_shell_window_class(std::string_view window_class)
{
	std::string folded = casefold(window_class);
	return folded == "progman" || folded == "workerw" || folded == "shell_traywnd";
}

enum class GamePackage { None, SteamRuntime, Game };

static GamePackage inspect_game_package(std::string_view exe_path)
{
	const auto exe = u8path(exe_path);
	const auto key = normalize_path_key(exe_path);
	if (!exe.is_absolute() || key.starts_with("\\\\"))
		return GamePackage::None; // don't perform filesystem probes against network shares on the OBS thread
	const bool steam = key.find("\\steamapps\\common\\") != std::string::npos;
	const bool store = steam || key.find("\\xboxgames\\") != std::string::npos || key.find("\\windowsapps\\") != std::string::npos;
	auto dir = exe.parent_path();
	std::error_code ec;
	auto file_exists = [&](const fs::path &file) { return fs::is_regular_file(dir / file, ec); };
	if (file_exists(exe.stem().wstring() + L".pck"))
		return GamePackage::Game; // a Godot export with its associated resource pack
	auto result = GamePackage::None;
	// A packaged game's executable may be several directories below the Steam/Xbox installation root.
	for (int depth = 0; depth < 6 && dir.has_relative_path(); ++depth) {
		if (file_exists(L"MicrosoftGame.config"))
			return GamePackage::Game;
		if (file_exists(L"steam_api64.dll") || file_exists(L"steam_api.dll")) {
			if (steam)
				return GamePackage::Game;
			result = GamePackage::SteamRuntime;
		}
		if (!store)
			break;
		dir = dir.parent_path();
		const auto name = casefold(path_u8(dir.filename()));
		if (name == "common" || name == "xboxgames" || name == "windowsapps")
			break;
	}
	return result;
}

static GamePackage game_package(std::string_view exe_path)
{
	// Class, focus and user rules remain live. Stable installation evidence is looked up only on an executable change.
	static thread_local std::string last_path;
	static thread_local GamePackage result = GamePackage::None;
	if (last_path != exe_path) {
		result = inspect_game_package(exe_path);
		last_path = exe_path;
	}
	return result;
}

bool is_capture_game_window(const WindowGeometry &g, std::string_view exe_path, const NamingRules &rules)
{
	constexpr unsigned long child = 0x40000000, minimized = 0x20000000, disabled = 0x08000000;
	if (exe_path.empty() || g.window_class.empty() || (g.style & (child | minimized | disabled)) ||
	    g.window.right <= g.window.left || g.window.bottom <= g.window.top)
		return false;
	const auto stem = casefold(exe_stem(exe_path));
	if (is_never_recorded_app(stem) || rules.other_names.contains(stem) ||
	    rules.other_names.contains(casefold(rules.app_clip_name(exe_path))))
		return false;

	const auto cls = casefold(g.window_class);
	if (is_shell_window_class(cls) || cls == "#32770" || cls.starts_with("chrome_widgetwin") || cls.starts_with("cef") ||
	    cls.starts_with("mozillawindowclass") || cls.starts_with("qt") || cls == "cabinetwclass" ||
	    cls == "applicationframewindow" || cls == "consolewindowclass" || cls.starts_with("windowsforms10."))
		return false;
	static const std::set<std::string, std::less<>> desktop_apps = {
		"applicationframehost", "mstsc", "msrdc", "screenclippinghost", "snippingtool", "sharex", "gamebar",
		"photos", "microsoft.photos", "powerpnt", "acrobat", "acrord32", "taskmgr", "wallpaper32", "wallpaper64",
	};
	if (stem.find("launcher") != std::string::npos || stem.starts_with("unrealeditor") || stem.starts_with("ue4editor") ||
	    stem == "unity" || stem == "steam" || stem.starts_with("crashreportclient") || desktop_apps.contains(stem))
		return false;

	// These are the engine's player windows. The OS foreground window may be bordered, maximized or fullscreen.
	if (cls == "unitywndclass" || cls == "unrealwindow" || cls == "valve001" || cls == "grcwindow" ||
	    (cls == "windowsclient" && stem == "robloxplayerbeta"))
		return true;

	// Preserve fullscreen discovery for custom engines without confusing a bordered, maximized app with a game.
	constexpr unsigned long visible = 0x10000000, caption = 0x00C00000, sizing_frame = 0x00040000;
	auto near = [](long a, long b) { return std::abs(static_cast<long long>(a) - b) <= 2; };
	if ((g.style & (visible | caption | sizing_frame)) == visible &&
	    near(g.window.left, g.monitor.left) && near(g.window.top, g.monitor.top) &&
	    near(g.window.right, g.monitor.right) && near(g.window.bottom, g.monitor.bottom))
		return true;

	// SDL and GLFW also power ordinary tools. Require runtime evidence in addition to their window.
	const bool render_window = cls == "sdl_app" || cls == "sdl_window" || cls == "glfw30" || cls == "lwjgl" || cls == "godot";
	const auto package = game_package(exe_path);
	return package == GamePackage::Game || (render_window && package == GamePackage::SteamRuntime);
}

bool is_fullscreen_game_window(const WindowGeometry &g, std::string_view exe_name, std::string_view app_name,
			       const std::set<std::string> &other_names)
{
	if (is_shell_window_class(g.window_class))
		return false;
	if ((g.style & STYLE_MAXIMIZE) && (g.style & STYLE_BORDER))
		return false;
	if (other_names.count(casefold(exe_stem(exe_name))) || other_names.count(casefold(app_name)))
		return false;
	return g.window.left <= g.monitor.left && g.window.top <= g.monitor.top && g.window.right >= g.monitor.right &&
	       g.window.bottom >= g.monitor.bottom;
}

std::optional<std::string> AutoSceneMachine::decide(double now, const std::string &current_scene, const std::string &fg_exe,
						     bool fg_is_game, const std::string &game_scene,
						     const std::string &desktop_scene, bool game_allowed)
{
	if (current_scene != game_scene && current_scene != desktop_scene) {
		lost_since.reset();
		return std::nullopt;
	}
	bool in_game = fg_is_game && hooked_exe && !hooked_exe->empty() && (*hooked_exe == HOOKED_EXE_UNKNOWN || *hooked_exe == fg_exe);

	if (current_scene == desktop_scene) {
		lost_since.reset();
		return in_game && game_allowed ? std::optional(game_scene) : std::nullopt;
	}
	if (!hooked_exe) {
		lost_since.reset();
		return desktop_scene;
	}
	if (in_game) {
		lost_since.reset();
		return std::nullopt;
	}
	if (!lost_since) {
		lost_since = now;
		return std::nullopt;
	}
	if (now - *lost_since > debounce_s) {
		lost_since.reset();
		return desktop_scene;
	}
	return std::nullopt;
}

void BlackFrameGuard::observe(double now, std::optional<int> value)
{
	luma = value;
	if (!is_black())
		black_since.reset();
	else if (!black_since)
		black_since = now;
}

bool BlackFrameGuard::fall_back(double now, const std::string &process)
{
	cooldown_until[process] = now + cooldown_s;
	black_since.reset();
	return rehooked.insert(process).second;
}

bool BlackFrameGuard::can_show_game(double now, const std::string &process) const
{
	auto found = cooldown_until.find(process);
	return now >= (found == cooldown_until.end() ? 0.0 : found->second) && !is_black();
}

int max_rgb(const unsigned char *raw, int width, int height, int linesize)
{
	int best = 0;
	for (int y = 0; y < height; y++) {
		const unsigned char *row = raw + (size_t)y * linesize;
		for (int x = 0; x < width; x++)
			best = std::max({best, (int)row[x * 4], (int)row[x * 4 + 1], (int)row[x * 4 + 2]});
	}
	return best;
}

std::vector<unsigned long> other_obs_pids(const std::vector<std::pair<unsigned long, std::string>> &processes, unsigned long own_pid)
{
	std::vector<unsigned long> out;
	for (auto &[pid, exe] : processes)
		if (pid != own_pid && casefold(exe) == OBS_PROCESS_NAME)
			out.push_back(pid);
	return out;
}

std::optional<std::string> describe_other_obs(const std::vector<std::pair<unsigned long, std::string>> &processes,
					      unsigned long own_pid,
					      const std::function<std::optional<std::string>(unsigned long)> &path_of)
{
	std::string out;
	for (unsigned long pid : other_obs_pids(processes, own_pid)) {
		if (!out.empty())
			out += ", ";
		out += path_of(pid).value_or(std::format("pid {}, path not readable", pid));
	}
	return out.empty() ? std::nullopt : std::optional(out);
}

} // namespace mr
