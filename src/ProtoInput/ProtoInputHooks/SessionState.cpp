#include "SessionState.h"

#include <shellscalingapi.h>
#include <cmath>

#include "FakeMouseKeyboard.h"
#include "RawInput.h"

namespace Proto
{

std::atomic<bool> SessionState::s_active{ false };
std::atomic<uint32_t> SessionState::s_flags{ 0u };
std::atomic<int32_t> SessionState::s_focusLoopIntervalMs{ 50 };
std::atomic<int32_t> SessionState::s_inputWidth{ 0 };
std::atomic<int32_t> SessionState::s_inputHeight{ 0 };
std::atomic<uintptr_t> SessionState::s_targetHwnd{ 0u };
std::atomic<int32_t> SessionState::s_clientWidth{ 0 };
std::atomic<int32_t> SessionState::s_clientHeight{ 0 };
std::atomic<int32_t> SessionState::s_physicalWidth{ 0 };
std::atomic<int32_t> SessionState::s_physicalHeight{ 0 };
std::atomic<uint32_t> SessionState::s_pressedMouseButtonsMask{ 0u };
std::atomic<uint64_t> SessionState::s_synthesizedEventsCount{ 0u };

namespace
{
using FnLogicalToPhysical = BOOL(WINAPI*)(HWND, LPPOINT);
using FnGetDpiForWindow = UINT(WINAPI*)(HWND);

FnLogicalToPhysical ResolveLogicalToPhysical() noexcept
{
	static FnLogicalToPhysical fn = []() -> FnLogicalToPhysical {
		HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
		return hUser32 ? reinterpret_cast<FnLogicalToPhysical>(GetProcAddress(hUser32, "LogicalToPhysicalPointForPerMonitorDPI")) : nullptr;
	}();
	return fn;
}

FnGetDpiForWindow ResolveGetDpiForWindow() noexcept
{
	static FnGetDpiForWindow fn = []() -> FnGetDpiForWindow {
		HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
		return hUser32 ? reinterpret_cast<FnGetDpiForWindow>(GetProcAddress(hUser32, "GetDpiForWindow")) : nullptr;
	}();
	return fn;
}
} // namespace

void SessionState::ApplyConfig(const MaaProtoPipe::WireConfig& cfg) noexcept
{
	s_flags.store(cfg.flags, std::memory_order_release);
	const int32_t interval = (cfg.focus_loop_interval_ms > 0) ? cfg.focus_loop_interval_ms : 50;
	s_focusLoopIntervalMs.store(interval, std::memory_order_relaxed);
	s_inputWidth.store(cfg.input_width > 0 ? cfg.input_width : 0, std::memory_order_relaxed);
	s_inputHeight.store(cfg.input_height > 0 ? cfg.input_height : 0, std::memory_order_relaxed);
}

void SessionState::RefreshGeometry(HWND hwnd) noexcept
{
	if (hwnd == nullptr || !IsWindow(hwnd))
		return;

	ScopedInternalBypass bypass;

	RECT rc{};
	if (!GetClientRect(hwnd, &rc))
		return;

	const int32_t cw = static_cast<int32_t>(rc.right - rc.left);
	const int32_t ch = static_cast<int32_t>(rc.bottom - rc.top);
	int32_t pw = cw;
	int32_t ph = ch;

	if (cw > 0 && ch > 0)
	{
		bool computedPhysical = false;
		if (auto fnL2P = ResolveLogicalToPhysical())
		{
			POINT tl{ rc.left, rc.top };
			POINT br{ rc.right, rc.bottom };
			if (ClientToScreen(hwnd, &tl) && ClientToScreen(hwnd, &br) &&
				fnL2P(hwnd, &tl) && fnL2P(hwnd, &br))
			{
				const int32_t candW = static_cast<int32_t>(br.x - tl.x);
				const int32_t candH = static_cast<int32_t>(br.y - tl.y);
				if (candW > 0 && candH > 0)
				{
					pw = candW;
					ph = candH;
					computedPhysical = true;
				}
			}
		}

		if (!computedPhysical)
		{
			HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
			UINT monDpiX = 96;
			UINT monDpiY = 96;
			if (hMon != nullptr && SUCCEEDED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &monDpiX, &monDpiY)))
			{
				UINT winDpi = 96;
				if (auto fnWinDpi = ResolveGetDpiForWindow())
				{
					const UINT d = fnWinDpi(hwnd);
					if (d > 0)
						winDpi = d;
				}
				if (winDpi > 0 && (monDpiX != winDpi || monDpiY != winDpi))
				{
					pw = static_cast<int32_t>(std::lround(static_cast<double>(cw) * monDpiX / winDpi));
					ph = static_cast<int32_t>(std::lround(static_cast<double>(ch) * monDpiY / winDpi));
				}
			}
		}
	}

	s_clientWidth.store(cw, std::memory_order_relaxed);
	s_clientHeight.store(ch, std::memory_order_relaxed);
	s_physicalWidth.store(pw, std::memory_order_relaxed);
	s_physicalHeight.store(ph, std::memory_order_relaxed);
}

void SessionState::SetMouseButtonPressed(int32_t contact, bool pressed) noexcept
{
	if (contact < 0 || contact > 4)
		return;
	const uint32_t bit = (1u << static_cast<uint32_t>(contact));
	if (pressed)
		s_pressedMouseButtonsMask.fetch_or(bit, std::memory_order_acq_rel);
	else
		s_pressedMouseButtonsMask.fetch_and(~bit, std::memory_order_acq_rel);
}

void SessionState::ResetForDeactivation() noexcept
{
	s_active.store(false, std::memory_order_release);
	s_flags.store(0u, std::memory_order_release);
	s_pressedMouseButtonsMask.store(0u, std::memory_order_release);
}

void SessionState::PopulateWireStatus(MaaProtoPipe::WireStatus& outStatus) noexcept
{
	const HWND hwnd = GetTargetHwnd();
	const bool active = IsActive();
	if (active && hwnd != nullptr)
	{
		RefreshGeometry(hwnd);
	}

	const POINT vpos = FakeMouseKeyboard::GetMousePos();

	outStatus.session_active = active ? 1u : 0u;
	outStatus.raw_input_mouse_subscribed = RawInput::IsMouseSubscribed() ? 1u : 0u;
	outStatus.raw_input_keyboard_subscribed = RawInput::IsKeyboardSubscribed() ? 1u : 0u;
	outStatus.reserved0 = 0u;
	outStatus.target_pid = static_cast<uint32_t>(GetCurrentProcessId());
	outStatus.target_hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd));
	outStatus.client_width = GetClientWidth();
	outStatus.client_height = GetClientHeight();
	outStatus.physical_width = GetPhysicalWidth();
	outStatus.physical_height = GetPhysicalHeight();
	outStatus.virtual_mouse_x = static_cast<int32_t>(vpos.x);
	outStatus.virtual_mouse_y = static_cast<int32_t>(vpos.y);
	outStatus.pressed_mouse_buttons_mask = GetPressedMouseButtonsMask();
	outStatus.active_flags = GetFlags();
	outStatus.synthesized_events_count = GetSynthesizedEventsCount();
}

} // namespace Proto
