// OBS rebuilds a lost graphics device (driver reset, hung GPU) in one place only: when a preview window presents a
// frame. In the tray it has no preview, and none can be created on a lost device, so the picture stayed frozen on one
// frame and the preview came up broken until OBS was restarted. This keeps one swap chain of a window that is never
// shown, made while the device is healthy, and presents on it once the device is lost: that makes OBS rebuild.
#include "plugin.h"

#include <windows.h>
#include <d3d11.h>

namespace mr {

static HWND guard_window;          // UI thread
static gs_swapchain_t *guard_swap; // graphics thread
static bool guard_lost;            // graphics thread: a loss is being handled, said once in the log
static std::atomic<bool> guard_recovered{false};

static HRESULT removed_reason()
{
	return static_cast<ID3D11Device *>(gs_get_device_obj())->GetDeviceRemovedReason();
}

static void guard_check(void *window)
{
	obs_enter_graphics();
	if (gs_get_device_type() == GS_DEVICE_DIRECT3D_11) {
		HRESULT reason = removed_reason();
		if (!guard_swap && reason == S_OK) {
			gs_init_data init{};
			init.window.hwnd = window;
			init.cx = init.cy = 8;
			init.format = GS_BGRA;
			init.zsformat = GS_ZS_NONE;
			guard_swap = gs_swapchain_create(&init);
			if (!guard_swap)
				blog(LOG_WARNING, "[Moment Replays] Graphics guard: no swap chain; a lost graphics device will need an OBS restart.");
		}
		// The test variable walks the same path on a healthy device (nothing is rebuilt then).
		static bool forced = test_mode() && GetEnvironmentVariableW(L"MOMENT_REPLAYS_TEST_DEVICE_LOST", nullptr, 0);
		if (reason != S_OK || forced) {
			if (!guard_lost)
				blog(LOG_WARNING, "[Moment Replays] Graphics guard: OBS's graphics device is lost (%08lX)%s", (unsigned long)reason,
				     guard_swap ? "; asking OBS to rebuild it." : " and there is no swap chain to rebuild it with: restart OBS.");
			guard_lost = true;
			forced = false;
			if (guard_swap) {
				gs_load_swapchain(guard_swap);
				gs_present(); // OBS rebuilds the device inside, when Windows reports the loss here
				gs_load_swapchain(nullptr);
				if (removed_reason() == S_OK) {
					blog(LOG_INFO, "[Moment Replays] Graphics guard: the graphics device works again.");
					guard_lost = false;
					guard_recovered = true;
				}
			}
		}
	}
	obs_leave_graphics();
}

static void guard_destroy(void *window)
{
	obs_enter_graphics();
	gs_swapchain_destroy(guard_swap);
	guard_swap = nullptr;
	obs_leave_graphics();
	PostMessageW(static_cast<HWND>(window), WM_CLOSE, 0, 0); // a window is destroyed by its own (UI) thread
}

void device_guard_tick()
{
	if (!guard_window)
		guard_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr,
					       GetModuleHandleW(nullptr), nullptr);
	if (guard_window)
		obs_queue_task(OBS_TASK_GRAPHICS, guard_check, guard_window, false);
}

bool device_guard_take_recovered()
{
	return guard_recovered.exchange(false);
}

void device_guard_stop()
{
	if (guard_window)
		obs_queue_task(OBS_TASK_GRAPHICS, guard_destroy, guard_window, false);
	guard_window = nullptr;
}

} // namespace mr
