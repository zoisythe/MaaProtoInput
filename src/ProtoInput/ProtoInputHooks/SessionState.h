#pragma once

#include <windows.h>
#include <atomic>
#include <cstdint>

#include "MaaProtoInput.h"
#include "MaaProtoPipe.h"
#include "InstallHooks.h"

namespace Proto
{

extern HMODULE hmodule;

class SessionState
{
private:
	static std::atomic<bool> s_active;
	static std::atomic<uint32_t> s_flags;
	static std::atomic<int32_t> s_focusLoopIntervalMs;
	static std::atomic<int32_t> s_inputWidth;
	static std::atomic<int32_t> s_inputHeight;
	static std::atomic<uintptr_t> s_targetHwnd;
	static std::atomic<int32_t> s_clientWidth;
	static std::atomic<int32_t> s_clientHeight;
	static std::atomic<int32_t> s_physicalWidth;
	static std::atomic<int32_t> s_physicalHeight;
	static std::atomic<uint32_t> s_pressedMouseButtonsMask;
	static std::atomic<uint64_t> s_synthesizedEventsCount;

public:
	static bool IsActive() noexcept
	{
		return s_active.load(std::memory_order_acquire);
	}

	static bool IsBypassOrInactive() noexcept
	{
		return g_internalBypass || !s_active.load(std::memory_order_acquire);
	}

	static uint32_t GetFlags() noexcept
	{
		return s_flags.load(std::memory_order_acquire);
	}

	static bool HasFlag(uint32_t flag) noexcept
	{
		return (s_flags.load(std::memory_order_acquire) & flag) != 0;
	}

	static bool IsActiveWithFlag(uint32_t flag) noexcept
	{
		return !g_internalBypass && s_active.load(std::memory_order_acquire) &&
			((s_flags.load(std::memory_order_acquire) & flag) != 0);
	}

	static void SetActive(bool active) noexcept
	{
		s_active.store(active, std::memory_order_release);
	}

	static void ApplyConfig(const MaaProtoPipe::WireConfig& cfg) noexcept;

	static int32_t GetFocusLoopIntervalMs() noexcept
	{
		return s_focusLoopIntervalMs.load(std::memory_order_relaxed);
	}

	static int32_t GetInputWidth() noexcept
	{
		return s_inputWidth.load(std::memory_order_relaxed);
	}

	static int32_t GetInputHeight() noexcept
	{
		return s_inputHeight.load(std::memory_order_relaxed);
	}

	static HWND GetTargetHwnd() noexcept
	{
		return reinterpret_cast<HWND>(s_targetHwnd.load(std::memory_order_acquire));
	}

	static void SetTargetHwnd(HWND hwnd) noexcept
	{
		s_targetHwnd.store(reinterpret_cast<uintptr_t>(hwnd), std::memory_order_release);
	}

	static int32_t GetClientWidth() noexcept { return s_clientWidth.load(std::memory_order_relaxed); }
	static int32_t GetClientHeight() noexcept { return s_clientHeight.load(std::memory_order_relaxed); }
	static int32_t GetPhysicalWidth() noexcept { return s_physicalWidth.load(std::memory_order_relaxed); }
	static int32_t GetPhysicalHeight() noexcept { return s_physicalHeight.load(std::memory_order_relaxed); }

	static void RefreshGeometry(HWND hwnd) noexcept;

	static uint32_t GetPressedMouseButtonsMask() noexcept
	{
		return s_pressedMouseButtonsMask.load(std::memory_order_acquire);
	}

	static void SetMouseButtonPressed(int32_t contact, bool pressed) noexcept;
	static void ClearPressedMouseButtons() noexcept
	{
		s_pressedMouseButtonsMask.store(0u, std::memory_order_release);
	}

	static uint64_t GetSynthesizedEventsCount() noexcept
	{
		return s_synthesizedEventsCount.load(std::memory_order_relaxed);
	}

	static void IncrementSynthesizedEvents(uint64_t delta = 1u) noexcept
	{
		s_synthesizedEventsCount.fetch_add(delta, std::memory_order_relaxed);
	}

	static void ResetSynthesizedEventsCount() noexcept
	{
		s_synthesizedEventsCount.store(0u, std::memory_order_relaxed);
	}

	static void ResetForDeactivation() noexcept;
	static void PopulateWireStatus(MaaProtoPipe::WireStatus& outStatus) noexcept;
};

} // namespace Proto
