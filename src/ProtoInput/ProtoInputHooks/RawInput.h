#pragma once

#include <windows.h>
#include <hidusage.h>
#include <atomic>
#include <cstdint>
#include <vector>

namespace Proto
{

class RawInput
{
public:
	static constexpr uint32_t kRingSize = 1024u;
	static constexpr uint32_t kRingMask = kRingSize - 1u;
	static constexpr uint32_t kHandleSig = 0xAB000000u;
	static constexpr uint32_t kHandleIdxMask = 0x003FFFFFu;

	static void SnapshotAndTakeover(HWND targetHwnd) noexcept;
	static void RestoreAfterDeactivation() noexcept;
	static void RecordAppRegistration(PCRAWINPUTDEVICE pRawInputDevices, UINT uiNumDevices) noexcept;

	static bool IsMouseSubscribed() noexcept;
	static bool IsKeyboardSubscribed() noexcept;

	static HRAWINPUT PushSyntheticRawInput(const RAWINPUT& input) noexcept;
	static void PushAndDispatchMouse(const RAWMOUSE& mouse) noexcept;
	static void PushAndDispatchKeyboard(const RAWKEYBOARD& keyboard) noexcept;

	static bool IsSyntheticRawInputHandle(HRAWINPUT handle, uint32_t& outSlot) noexcept;
	static bool ReadRingSlot(uint32_t slot, RAWINPUT& outInput) noexcept;

	static bool HasPendingBufferedRawInput() noexcept;
	static uint32_t DrainBufferedRawInput(PRAWINPUT outBuffer, uint32_t maxCount) noexcept;
};

} // namespace Proto
