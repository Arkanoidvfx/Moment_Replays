// The sound of this PC by program: one program's alone, or everything except that program (Windows 10 2004 and newer).
// OBS's own Application Audio Capture only does the first, and finds the program by a visible window; this one finds it
// by name, so a program in the tray is heard too.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace mr {

// The process of that name whose parent is not one of them: its tree is the whole program. 0 = it is not running.
uint32_t program_root_pid(const std::wstring &exe);

class AppAudio {
public:
	// 32-bit float, stereo, interleaved, at the rate asked for. Called on the capture thread.
	using Sink = std::function<void(const float *samples, uint32_t frames)>;

	// except = false: only `exe` (nothing while it is not running). except = true: everything but `exe`.
	AppAudio(std::wstring exe, bool except, uint32_t rate, Sink sink);
	~AppAudio();
	AppAudio(const AppAudio &) = delete;
	AppAudio &operator=(const AppAudio &) = delete;

private:
	void run();
	std::string capture(uint32_t target, uint32_t program);
	void say(std::string text); // each state once, not at every retry

	const std::wstring exe_;
	const bool except_;
	const uint32_t rate_;
	const Sink sink_;
	void *stop_; // event: set = leave
	std::string said_;
	std::thread thread_;
};

} // namespace mr
