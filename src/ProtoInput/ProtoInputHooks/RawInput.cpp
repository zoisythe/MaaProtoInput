#include "RawInput.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "InstallHooks.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
struct RingSlot
{
	std::atomic<uint32_t> version{ 0u };
	RAWINPUT data{};
};

RingSlot g_ring[RawInput::kRingSize]{};
std::atomic<uint32_t> g_writeSeq{ 0u };
std::atomic<uint32_t> g_bufferReadSeq{ 0u };

std::mutex g_rawInputMutex{};
std::vector<RAWINPUTDEVICE> g_savedDevices{};
std::vector<HWND> g_mouseForwardingWindows{};
std::vector<HWND> g_keyboardForwardingWindows{};
std::atomic<bool> g_mouseSubscribed{ false };
std::atomic<bool> g_keyboardSubscribed{ false };
std::atomic<HANDLE> g_fakeMouseDevice{ reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x00010001u)) };
std::atomic<HANDLE> g_fakeKeyboardDevice{ reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x00010002u)) };

void AddUniqueHwnd(std::vector<HWND>& list, HWND hwnd)
{
	if (hwnd == nullptr)
		return;
	if (std::find(list.begin(), list.end(), hwnd) == list.end())
	{
		list.push_back(hwnd);
	}
}

void RebuildSubscriptionsLocked(HWND fallbackHwnd)
{
	g_mouseForwardingWindows.clear();
	g_keyboardForwardingWindows.clear();
	bool mouseSub = false;
	bool kbSub = false;

	for (const auto& dev : g_savedDevices)
	{
		if ((dev.dwFlags & RIDEV_REMOVE) != 0)
			continue;

		if (dev.usUsagePage == HID_USAGE_PAGE_GENERIC)
		{
			HWND dest = (dev.hwndTarget != nullptr) ? dev.hwndTarget : fallbackHwnd;
			if (dev.usUsage == HID_USAGE_GENERIC_MOUSE)
			{
				mouseSub = true;
				AddUniqueHwnd(g_mouseForwardingWindows, dest);
			}
			else if (dev.usUsage == HID_USAGE_GENERIC_KEYBOARD)
			{
				kbSub = true;
				AddUniqueHwnd(g_keyboardForwardingWindows, dest);
			}
		}
	}

	g_mouseSubscribed.store(mouseSub, std::memory_order_release);
	g_keyboardSubscribed.store(kbSub, std::memory_order_release);
}

void ProbeRealDeviceHandles() noexcept
{
	ScopedInternalBypass bypass;
	UINT numDevices = 0;
	if (GetRawInputDeviceList(nullptr, &numDevices, sizeof(RAWINPUTDEVICELIST)) != 0 || numDevices == 0)
		return;

	auto list = std::make_unique<RAWINPUTDEVICELIST[]>(numDevices);
	const UINT got = GetRawInputDeviceList(list.get(), &numDevices, sizeof(RAWINPUTDEVICELIST));
	if (got == static_cast<UINT>(-1))
		return;

	HANDLE mouseDev = nullptr;
	HANDLE kbDev = nullptr;
	for (UINT i = 0; i < got; ++i)
	{
		if (mouseDev == nullptr && list[i].dwType == RIM_TYPEMOUSE && list[i].hDevice != nullptr)
			mouseDev = list[i].hDevice;
		if (kbDev == nullptr && list[i].dwType == RIM_TYPEKEYBOARD && list[i].hDevice != nullptr)
			kbDev = list[i].hDevice;
	}

	if (mouseDev != nullptr)
		g_fakeMouseDevice.store(mouseDev, std::memory_order_release);
	if (kbDev != nullptr)
		g_fakeKeyboardDevice.store(kbDev, std::memory_order_release);
}

void ResetRingBuffer() noexcept
{
	g_writeSeq.store(0u, std::memory_order_release);
	g_bufferReadSeq.store(0u, std::memory_order_release);
	for (uint32_t i = 0; i < RawInput::kRingSize; ++i)
	{
		g_ring[i].version.store(0u, std::memory_order_release);
	}
}
} // namespace

void RawInput::SnapshotAndTakeover(HWND targetHwnd) noexcept
{
	ResetRingBuffer();
	ProbeRealDeviceHandles();

	std::vector<RAWINPUTDEVICE> snapshot;
	{
		ScopedInternalBypass bypass;
		UINT numDevices = 0;
		GetRegisteredRawInputDevices(nullptr, &numDevices, sizeof(RAWINPUTDEVICE));
		if (numDevices > 0)
		{
			snapshot.resize(numDevices);
			const UINT ret = GetRegisteredRawInputDevices(snapshot.data(), &numDevices, sizeof(RAWINPUTDEVICE));
			if (ret == static_cast<UINT>(-1))
			{
				snapshot.clear();
			}
			else
			{
				snapshot.resize(ret);
			}
		}

		// Unregister real mouse and keyboard RawInput from the OS individually.
		// Never register RIDEV_INPUTSINK!
		RAWINPUTDEVICE removeMouse{};
		removeMouse.usUsagePage = HID_USAGE_PAGE_GENERIC;
		removeMouse.usUsage = HID_USAGE_GENERIC_MOUSE;
		removeMouse.dwFlags = RIDEV_REMOVE;
		removeMouse.hwndTarget = nullptr;
		RegisterRawInputDevices(&removeMouse, 1, sizeof(RAWINPUTDEVICE));

		RAWINPUTDEVICE removeKeyboard{};
		removeKeyboard.usUsagePage = HID_USAGE_PAGE_GENERIC;
		removeKeyboard.usUsage = HID_USAGE_GENERIC_KEYBOARD;
		removeKeyboard.dwFlags = RIDEV_REMOVE;
		removeKeyboard.hwndTarget = nullptr;
		RegisterRawInputDevices(&removeKeyboard, 1, sizeof(RAWINPUTDEVICE));
	}

	std::lock_guard<std::mutex> lock(g_rawInputMutex);
	g_savedDevices = std::move(snapshot);
	RebuildSubscriptionsLocked(targetHwnd);
}

void RawInput::RestoreAfterDeactivation() noexcept
{
	std::vector<RAWINPUTDEVICE> devicesToRestore;
	{
		std::lock_guard<std::mutex> lock(g_rawInputMutex);
		devicesToRestore = g_savedDevices;
		g_savedDevices.clear();
		g_mouseForwardingWindows.clear();
		g_keyboardForwardingWindows.clear();
		g_mouseSubscribed.store(false, std::memory_order_release);
		g_keyboardSubscribed.store(false, std::memory_order_release);
	}

	ResetRingBuffer();

	if (!devicesToRestore.empty())
	{
		ScopedInternalBypass bypass;
		std::vector<RAWINPUTDEVICE> validDevices;
		validDevices.reserve(devicesToRestore.size());

		for (const auto& dev : devicesToRestore)
		{
			if ((dev.dwFlags & RIDEV_REMOVE) != 0)
				continue;
			if (dev.hwndTarget != nullptr && !IsWindow(dev.hwndTarget))
				continue;
			validDevices.push_back(dev);
		}

		if (!validDevices.empty())
		{
			if (!RegisterRawInputDevices(validDevices.data(), static_cast<UINT>(validDevices.size()), sizeof(RAWINPUTDEVICE)))
			{
				// Fallback: re-register individually so one invalid device does not prevent others from restoring
				for (const auto& dev : validDevices)
				{
					RegisterRawInputDevices(&dev, 1, sizeof(RAWINPUTDEVICE));
				}
			}
		}
	}
}

void RawInput::RecordAppRegistration(PCRAWINPUTDEVICE pRawInputDevices, UINT uiNumDevices) noexcept
{
	if (pRawInputDevices == nullptr || uiNumDevices == 0)
		return;

	std::lock_guard<std::mutex> lock(g_rawInputMutex);

	for (UINT i = 0; i < uiNumDevices; ++i)
	{
		const RAWINPUTDEVICE& dev = pRawInputDevices[i];
		auto it = std::find_if(
			g_savedDevices.begin(),
			g_savedDevices.end(),
			[&](const RAWINPUTDEVICE& existing) {
				return existing.usUsagePage == dev.usUsagePage && existing.usUsage == dev.usUsage;
			});

		if ((dev.dwFlags & RIDEV_REMOVE) != 0)
		{
			if (it != g_savedDevices.end())
				g_savedDevices.erase(it);
		}
		else
		{
			if (it != g_savedDevices.end())
				*it = dev;
			else
				g_savedDevices.push_back(dev);
		}
	}

	RebuildSubscriptionsLocked(SessionState::GetTargetHwnd());
}

bool RawInput::IsMouseSubscribed() noexcept
{
	return g_mouseSubscribed.load(std::memory_order_acquire);
}

bool RawInput::IsKeyboardSubscribed() noexcept
{
	return g_keyboardSubscribed.load(std::memory_order_acquire);
}

HRAWINPUT RawInput::PushSyntheticRawInput(const RAWINPUT& input) noexcept
{
	const uint32_t seq = g_writeSeq.fetch_add(1u, std::memory_order_relaxed);
	const uint32_t slotIdx = seq & kRingMask;
	RingSlot& slot = g_ring[slotIdx];

	// Seqlock write: odd version marks write in progress, even > 0 marks published.
	const uint32_t prevVer = slot.version.load(std::memory_order_relaxed);
	const uint32_t writeVer = (prevVer + 1u) | 1u;
	slot.version.store(writeVer, std::memory_order_release);
	slot.data = input;
	slot.version.store(writeVer + 1u, std::memory_order_release);

	const uintptr_t encoded = static_cast<uintptr_t>(kHandleSig | (slotIdx & kHandleIdxMask));
	return reinterpret_cast<HRAWINPUT>(encoded);
}

void RawInput::PushAndDispatchMouse(const RAWMOUSE& mouse) noexcept
{
	RAWINPUT raw{};
	raw.header.dwType = RIM_TYPEMOUSE;
	raw.header.dwSize = static_cast<DWORD>(sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE));
	raw.header.hDevice = g_fakeMouseDevice.load(std::memory_order_acquire);
	raw.header.wParam = RIM_INPUT;
	raw.data.mouse = mouse;

	const HRAWINPUT handle = PushSyntheticRawInput(raw);

	std::vector<HWND> targets;
	{
		std::lock_guard<std::mutex> lock(g_rawInputMutex);
		targets = g_mouseForwardingWindows;
	}

	bool postedAny = false;
	for (HWND hwnd : targets)
	{
		if (hwnd != nullptr && IsWindow(hwnd))
		{
			PostMessageW(hwnd, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(handle));
			postedAny = true;
		}
	}

	if (!postedAny)
	{
		HWND fallback = SessionState::GetTargetHwnd();
		if (fallback != nullptr && IsWindow(fallback))
		{
			PostMessageW(fallback, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(handle));
		}
	}
}

void RawInput::PushAndDispatchKeyboard(const RAWKEYBOARD& keyboard) noexcept
{
	RAWINPUT raw{};
	raw.header.dwType = RIM_TYPEKEYBOARD;
	raw.header.dwSize = static_cast<DWORD>(sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD));
	raw.header.hDevice = g_fakeKeyboardDevice.load(std::memory_order_acquire);
	raw.header.wParam = RIM_INPUT;
	raw.data.keyboard = keyboard;

	const HRAWINPUT handle = PushSyntheticRawInput(raw);

	std::vector<HWND> targets;
	{
		std::lock_guard<std::mutex> lock(g_rawInputMutex);
		targets = g_keyboardForwardingWindows;
	}

	bool postedAny = false;
	for (HWND hwnd : targets)
	{
		if (hwnd != nullptr && IsWindow(hwnd))
		{
			PostMessageW(hwnd, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(handle));
			postedAny = true;
		}
	}

	if (!postedAny)
	{
		HWND fallback = SessionState::GetTargetHwnd();
		if (fallback != nullptr && IsWindow(fallback))
		{
			PostMessageW(fallback, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(handle));
		}
	}
}

bool RawInput::IsSyntheticRawInputHandle(HRAWINPUT handle, uint32_t& outSlot) noexcept
{
	const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
	if ((raw & ~static_cast<uintptr_t>(kHandleIdxMask)) != static_cast<uintptr_t>(kHandleSig))
		return false;

	const uint32_t slot = static_cast<uint32_t>(raw & kHandleIdxMask);
	if (slot >= kRingSize)
		return false;

	outSlot = slot;
	return true;
}

bool RawInput::ReadRingSlot(uint32_t slotIdx, RAWINPUT& outInput) noexcept
{
	if (slotIdx >= kRingSize)
		return false;

	const RingSlot& slot = g_ring[slotIdx];
	for (int attempt = 0; attempt < 8; ++attempt)
	{
		const uint32_t v1 = slot.version.load(std::memory_order_acquire);
		if (v1 == 0u || (v1 & 1u) != 0u)
			continue;

		RAWINPUT copy = slot.data;
		std::atomic_thread_fence(std::memory_order_acquire);
		const uint32_t v2 = slot.version.load(std::memory_order_relaxed);
		if (v1 == v2)
		{
			outInput = copy;
			return true;
		}
	}

	return false;
}

bool RawInput::HasPendingBufferedRawInput() noexcept
{
	const uint32_t readIdx = g_bufferReadSeq.load(std::memory_order_acquire);
	const uint32_t writeIdx = g_writeSeq.load(std::memory_order_acquire);
	return static_cast<int32_t>(writeIdx - readIdx) > 0;
}

uint32_t RawInput::DrainBufferedRawInput(PRAWINPUT outBuffer, uint32_t maxCount) noexcept
{
	if (outBuffer == nullptr || maxCount == 0u)
		return 0u;

	uint32_t copied = 0u;
	while (copied < maxCount)
	{
		uint32_t readIdx = g_bufferReadSeq.load(std::memory_order_acquire);
		const uint32_t writeIdx = g_writeSeq.load(std::memory_order_acquire);
		const int32_t available = static_cast<int32_t>(writeIdx - readIdx);
		if (available <= 0)
			break;

		// If producer wrapped past our read cursor, jump forward to oldest valid slot
		if (static_cast<uint32_t>(available) > kRingSize)
		{
			const uint32_t catchupIdx = writeIdx - kRingSize;
			g_bufferReadSeq.compare_exchange_weak(readIdx, catchupIdx, std::memory_order_acq_rel);
			continue;
		}

		if (!g_bufferReadSeq.compare_exchange_weak(readIdx, readIdx + 1u, std::memory_order_acq_rel))
			continue;

		RAWINPUT item{};
		if (ReadRingSlot(readIdx & kRingMask, item))
		{
			// Pad dwSize to full sizeof(RAWINPUT) so NEXTRAWINPUTBLOCK advances cleanly across adjacent array elements
			item.header.dwSize = static_cast<DWORD>(sizeof(RAWINPUT));
			outBuffer[copied++] = item;
		}
	}

	return copied;
}

} // namespace Proto
