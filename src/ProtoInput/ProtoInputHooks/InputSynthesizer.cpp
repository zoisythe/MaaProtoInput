#include "InputSynthesizer.h"

#include <atomic>
#include <cmath>
#include <string>

#include "FakeMouseKeyboard.h"
#include "InputMsgTranslator.h"
#include "InstallHooks.h"
#include "MaaProtoInput.h"
#include "MessageFilterHook.h"
#include "RawInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
struct MouseButtonSpec
{
	int vk;
	USHORT riDownFlag;
	USHORT riUpFlag;
	UINT wmDownMsg;
	UINT wmUpMsg;
	WPARAM xButtonWord;
};

constexpr MouseButtonSpec kMouseButtons[5] = {
	// 0: Left
	{ VK_LBUTTON, RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP, WM_LBUTTONDOWN, WM_LBUTTONUP, 0u },
	// 1: Right
	{ VK_RBUTTON, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP, WM_RBUTTONDOWN, WM_RBUTTONUP, 0u },
	// 2: Middle
	{ VK_MBUTTON, RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, WM_MBUTTONDOWN, WM_MBUTTONUP, 0u },
	// 3: X1
	{ VK_XBUTTON1, RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP, WM_XBUTTONDOWN, WM_XBUTTONUP, static_cast<WPARAM>(XBUTTON1) << 16 },
	// 4: X2
	{ VK_XBUTTON2, RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP, WM_XBUTTONDOWN, WM_XBUTTONUP, static_cast<WPARAM>(XBUTTON2) << 16 },
};

std::atomic<HWND> g_lastChildHwnd{ nullptr };

POINT MapInputPoint(HWND targetHwnd, int32_t inX, int32_t inY) noexcept
{
	SessionState::RefreshGeometry(targetHwnd);

	const int32_t cw = SessionState::GetClientWidth();
	const int32_t ch = SessionState::GetClientHeight();
	const int32_t pw = SessionState::GetPhysicalWidth();
	const int32_t ph = SessionState::GetPhysicalHeight();
	const int32_t cfgW = SessionState::GetInputWidth();
	const int32_t cfgH = SessionState::GetInputHeight();

	int32_t outX = inX;
	int32_t outY = inY;

	if (cfgW > 0 && cfgH > 0 && cw > 0 && ch > 0)
	{
		outX = static_cast<int32_t>(std::lround(static_cast<double>(inX) * cw / cfgW));
		outY = static_cast<int32_t>(std::lround(static_cast<double>(inY) * ch / cfgH));
	}
	else if (SessionState::HasFlag(MaaProtoFlag_AutoDpiScale) &&
		pw > 0 && ph > 0 && cw > 0 && ch > 0 && (pw != cw || ph != ch))
	{
		outX = static_cast<int32_t>(std::lround(static_cast<double>(inX) * cw / pw));
		outY = static_cast<int32_t>(std::lround(static_cast<double>(inY) * ch / ph));
	}

	return POINT{ outX, outY };
}

HWND FindDeepestChildAtClientPoint(HWND rootHwnd, POINT rootClientPt, POINT& outChildPt) noexcept
{
	if (rootHwnd == nullptr || !IsWindow(rootHwnd))
		return nullptr;

	ScopedInternalBypass bypass;
	HWND cur = rootHwnd;
	POINT pt = rootClientPt;

	for (int depth = 0; depth < 32; ++depth)
	{
		HWND child = ChildWindowFromPointEx(cur, pt, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
		if (child == nullptr || child == cur || !IsWindow(child))
			break;

		POINT nextPt = pt;
		MapWindowPoints(cur, child, &nextPt, 1);
		cur = child;
		pt = nextPt;
	}

	if (cur == rootHwnd)
		return nullptr;

	outChildPt = pt;
	return cur;
}

void PostMouseMessage(HWND targetHwnd, UINT msg, WPARAM wParam, POINT clientPt) noexcept
{
	PostMessageW(targetHwnd, msg, wParam, MAKELPARAM(clientPt.x, clientPt.y));

	if (SessionState::HasFlag(MaaProtoFlag_MessageSubWindows))
	{
		POINT childPt{};
		HWND child = FindDeepestChildAtClientPoint(targetHwnd, clientPt, childPt);
		if (child != nullptr)
		{
			g_lastChildHwnd.store(child, std::memory_order_release);
			PostMessageW(child, msg, wParam, MAKELPARAM(childPt.x, childPt.y));
		}
		else
		{
			g_lastChildHwnd.store(nullptr, std::memory_order_release);
		}
	}
}

POINT ClientToScreenBypass(HWND hwnd, POINT clientPt) noexcept
{
	POINT pt = clientPt;
	if (hwnd != nullptr)
	{
		ScopedInternalBypass bypass;
		ClientToScreen(hwnd, &pt);
	}
	return pt;
}

HWND ResolveKeyboardSubWindow(HWND targetHwnd) noexcept
{
	if (!SessionState::HasFlag(MaaProtoFlag_MessageSubWindows))
		return nullptr;

	HWND child = g_lastChildHwnd.load(std::memory_order_acquire);
	if (child != nullptr && child != targetHwnd && IsWindow(child) && IsChild(targetHwnd, child))
		return child;

	return nullptr;
}

bool SendKeyEvent(int32_t vkCode, bool pressed) noexcept
{
	if (vkCode <= 0 || vkCode >= 256)
		return false;

	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	const bool wasPressed = FakeMouseKeyboard::IsKeyStatePressed(vkCode);
	const bool isAltKey = (vkCode == VK_MENU || vkCode == VK_LMENU || vkCode == VK_RMENU);
	const bool isCtrlOrShift = (vkCode == VK_CONTROL || vkCode == VK_LCONTROL || vkCode == VK_RCONTROL ||
		vkCode == VK_SHIFT || vkCode == VK_LSHIFT || vkCode == VK_RSHIFT);
	const bool altHeldBefore = FakeMouseKeyboard::IsKeyStatePressed(VK_MENU);
	const bool useSysKey = isAltKey || (altHeldBefore && !isCtrlOrShift);

	FakeMouseKeyboard::ReceivedKeyPressOrRelease(vkCode, pressed);

	const UINT scanCode = MapVirtualKeyW(static_cast<UINT>(vkCode), MAPVK_VK_TO_VSC);
	const bool isExtended = FakeMouseKeyboard::IsExtendedKey(vkCode);
	const UINT msg = pressed
		? (useSysKey ? WM_SYSKEYDOWN : WM_KEYDOWN)
		: (useSysKey ? WM_SYSKEYUP : WM_KEYUP);

	if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
	{
		RAWKEYBOARD rk{};
		rk.MakeCode = static_cast<USHORT>(scanCode);
		rk.Flags = static_cast<USHORT>((pressed ? RI_KEY_MAKE : RI_KEY_BREAK) | (isExtended ? RI_KEY_E0 : 0u));
		rk.Reserved = 0u;
		rk.VKey = static_cast<USHORT>(vkCode);
		rk.Message = msg;
		rk.ExtraInformation = 0u;
		RawInput::PushAndDispatchKeyboard(rk);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendWindowMessages))
	{
		LPARAM lp = 1; // Repeat count = 1
		lp |= (static_cast<LPARAM>(scanCode & 0xFFu) << 16);
		if (isExtended)
			lp |= (static_cast<LPARAM>(1u) << 24);
		if (useSysKey && altHeldBefore && !isAltKey)
			lp |= (static_cast<LPARAM>(1u) << 29);

		if (pressed)
		{
			if (wasPressed)
				lp |= (static_cast<LPARAM>(1u) << 30);
		}
		else
		{
			lp |= (static_cast<LPARAM>(1u) << 30); // Previous key state
			lp |= (static_cast<LPARAM>(1u) << 31); // Transition state
		}

		lp |= MessageFilterHook::kKeyMessageSig;

		PostMessageW(targetHwnd, msg, static_cast<WPARAM>(vkCode), lp);
		if (HWND child = ResolveKeyboardSubWindow(targetHwnd))
		{
			PostMessageW(child, msg, static_cast<WPARAM>(vkCode), lp);
		}
	}

	SessionState::IncrementSynthesizedEvents(1u);
	return true;
}
} // namespace

void InputSynthesizer::Reset() noexcept
{
	g_lastChildHwnd.store(nullptr, std::memory_order_release);
}

bool InputSynthesizer::MoveCursor(int32_t x, int32_t y) noexcept
{
	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	const POINT mapped = MapInputPoint(targetHwnd, x, y);
	const POINT oldPos = FakeMouseKeyboard::GetMousePos();
	FakeMouseKeyboard::SetMousePos(mapped.x, mapped.y);
	const POINT newPos = FakeMouseKeyboard::GetMousePos();

	const LONG dx = newPos.x - oldPos.x;
	const LONG dy = newPos.y - oldPos.y;

	if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
	{
		RAWMOUSE rm{};
		rm.usFlags = MOUSE_MOVE_RELATIVE;
		rm.lLastX = dx;
		rm.lLastY = dy;
		RawInput::PushAndDispatchMouse(rm);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendWindowMessages))
	{
		const WPARAM wp = FakeMouseKeyboard::GetMouseMkFlags() | MessageFilterHook::kMouseMessageSig;
		PostMouseMessage(targetHwnd, WM_MOUSEMOVE, wp, newPos);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendPointerMessages))
	{
		InputMsgTranslator::PostPointerMove(targetHwnd, ClientToScreenBypass(targetHwnd, newPos));
	}

	SessionState::IncrementSynthesizedEvents(1u);
	return true;
}

bool InputSynthesizer::TouchDown(int32_t contact, int32_t x, int32_t y, int32_t pressure) noexcept
{
	(void)pressure;
	if (contact < 0 || contact > 4)
		return false;

	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	const MouseButtonSpec& btn = kMouseButtons[contact];

	const POINT mapped = MapInputPoint(targetHwnd, x, y);
	const POINT oldPos = FakeMouseKeyboard::GetMousePos();
	FakeMouseKeyboard::SetMousePos(mapped.x, mapped.y);
	const POINT newPos = FakeMouseKeyboard::GetMousePos();

	const LONG dx = newPos.x - oldPos.x;
	const LONG dy = newPos.y - oldPos.y;

	const bool sendMessages = SessionState::HasFlag(MaaProtoFlag_SendWindowMessages);
	if (sendMessages && (dx != 0 || dy != 0))
	{
		const WPARAM moveWp = FakeMouseKeyboard::GetMouseMkFlags() | MessageFilterHook::kMouseMessageSig;
		PostMouseMessage(targetHwnd, WM_MOUSEMOVE, moveWp, newPos);
	}

	FakeMouseKeyboard::ReceivedKeyPressOrRelease(btn.vk, true);
	SessionState::SetMouseButtonPressed(contact, true);

	if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
	{
		RAWMOUSE rm{};
		rm.usFlags = MOUSE_MOVE_RELATIVE;
		rm.usButtonFlags = btn.riDownFlag;
		rm.lLastX = dx;
		rm.lLastY = dy;
		RawInput::PushAndDispatchMouse(rm);
	}

	if (sendMessages)
	{
		const WPARAM downWp = FakeMouseKeyboard::GetMouseMkFlags() | btn.xButtonWord | MessageFilterHook::kMouseMessageSig;
		PostMouseMessage(targetHwnd, btn.wmDownMsg, downWp, newPos);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendPointerMessages))
	{
		InputMsgTranslator::PostPointerButton(targetHwnd, contact, true, ClientToScreenBypass(targetHwnd, newPos));
	}

	SessionState::IncrementSynthesizedEvents(1u);
	return true;
}

bool InputSynthesizer::TouchMove(int32_t contact, int32_t x, int32_t y, int32_t pressure) noexcept
{
	(void)pressure;
	if (contact < 0 || contact > 4)
		return false;

	return MoveCursor(x, y);
}

bool InputSynthesizer::TouchUp(int32_t contact) noexcept
{
	if (contact < 0 || contact > 4)
		return false;

	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	const MouseButtonSpec& btn = kMouseButtons[contact];
	const POINT curPos = FakeMouseKeyboard::GetMousePos();

	FakeMouseKeyboard::ReceivedKeyPressOrRelease(btn.vk, false);
	SessionState::SetMouseButtonPressed(contact, false);

	if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
	{
		RAWMOUSE rm{};
		rm.usFlags = MOUSE_MOVE_RELATIVE;
		rm.usButtonFlags = btn.riUpFlag;
		rm.lLastX = 0;
		rm.lLastY = 0;
		RawInput::PushAndDispatchMouse(rm);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendWindowMessages))
	{
		const WPARAM upWp = FakeMouseKeyboard::GetMouseMkFlags() | btn.xButtonWord | MessageFilterHook::kMouseMessageSig;
		PostMouseMessage(targetHwnd, btn.wmUpMsg, upWp, curPos);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendPointerMessages))
	{
		InputMsgTranslator::PostPointerButton(targetHwnd, contact, false, ClientToScreenBypass(targetHwnd, curPos));
	}

	SessionState::IncrementSynthesizedEvents(1u);
	return true;
}

bool InputSynthesizer::Scroll(int32_t dx, int32_t dy) noexcept
{
	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	const POINT curPos = FakeMouseKeyboard::GetMousePos();
	const POINT screenPos = ClientToScreenBypass(targetHwnd, curPos);
	const LPARAM screenLp = MAKELPARAM(screenPos.x, screenPos.y);
	const WORD mkLow = static_cast<WORD>((FakeMouseKeyboard::GetMouseMkFlags() & 0x00FFu) | MessageFilterHook::kWheelMessageSig);

	if (dy != 0)
	{
		if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
		{
			RAWMOUSE rm{};
			rm.usFlags = MOUSE_MOVE_RELATIVE;
			rm.usButtonFlags = RI_MOUSE_WHEEL;
			rm.usButtonData = static_cast<USHORT>(static_cast<SHORT>(dy));
			RawInput::PushAndDispatchMouse(rm);
		}

		if (SessionState::HasFlag(MaaProtoFlag_SendWindowMessages))
		{
			const WPARAM wp = MAKEWPARAM(mkLow, static_cast<WORD>(static_cast<SHORT>(dy)));
			PostMessageW(targetHwnd, WM_MOUSEWHEEL, wp, screenLp);
			if (SessionState::HasFlag(MaaProtoFlag_MessageSubWindows))
			{
				POINT childPt{};
				if (HWND child = FindDeepestChildAtClientPoint(targetHwnd, curPos, childPt))
				{
					PostMessageW(child, WM_MOUSEWHEEL, wp, screenLp);
				}
			}
		}

		if (SessionState::HasFlag(MaaProtoFlag_SendPointerMessages))
		{
			InputMsgTranslator::PostPointerWheel(targetHwnd, dy, screenPos);
		}
	}

	if (dx != 0)
	{
		if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
		{
			RAWMOUSE rm{};
			rm.usFlags = MOUSE_MOVE_RELATIVE;
			rm.usButtonFlags = RI_MOUSE_HWHEEL;
			rm.usButtonData = static_cast<USHORT>(static_cast<SHORT>(dx));
			RawInput::PushAndDispatchMouse(rm);
		}

		if (SessionState::HasFlag(MaaProtoFlag_SendWindowMessages))
		{
			const WPARAM wp = MAKEWPARAM(mkLow, static_cast<WORD>(static_cast<SHORT>(dx)));
			PostMessageW(targetHwnd, WM_MOUSEHWHEEL, wp, screenLp);
			if (SessionState::HasFlag(MaaProtoFlag_MessageSubWindows))
			{
				POINT childPt{};
				if (HWND child = FindDeepestChildAtClientPoint(targetHwnd, curPos, childPt))
				{
					PostMessageW(child, WM_MOUSEHWHEEL, wp, screenLp);
				}
			}
		}
	}

	SessionState::IncrementSynthesizedEvents(1u);
	return true;
}

bool InputSynthesizer::RelativeMove(int32_t dx, int32_t dy) noexcept
{
	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	SessionState::RefreshGeometry(targetHwnd);
	FakeMouseKeyboard::AddMouseDelta(dx, dy);
	const POINT newPos = FakeMouseKeyboard::GetMousePos();

	if (SessionState::HasFlag(MaaProtoFlag_SendRawInput))
	{
		RAWMOUSE rm{};
		rm.usFlags = MOUSE_MOVE_RELATIVE;
		rm.lLastX = static_cast<LONG>(dx);
		rm.lLastY = static_cast<LONG>(dy);
		RawInput::PushAndDispatchMouse(rm);
	}

	if (SessionState::HasFlag(MaaProtoFlag_SendWindowMessages))
	{
		const WPARAM wp = FakeMouseKeyboard::GetMouseMkFlags() | MessageFilterHook::kMouseMessageSig;
		PostMouseMessage(targetHwnd, WM_MOUSEMOVE, wp, newPos);
	}

	SessionState::IncrementSynthesizedEvents(1u);
	return true;
}

bool InputSynthesizer::KeyDown(int32_t vkCode) noexcept
{
	return SendKeyEvent(vkCode, true);
}

bool InputSynthesizer::KeyUp(int32_t vkCode) noexcept
{
	return SendKeyEvent(vkCode, false);
}

bool InputSynthesizer::InputText(const char* utf8Text, uint32_t textLen) noexcept
{
	HWND targetHwnd = SessionState::GetTargetHwnd();
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
		return false;

	if (textLen == 0u)
		return true;

	if (utf8Text == nullptr || textLen > MaaProtoPipe::kMaxTextUtf8Bytes)
		return false;

	const int wideLen = MultiByteToWideChar(CP_UTF8, 0, utf8Text, static_cast<int>(textLen), nullptr, 0);
	if (wideLen <= 0)
		return false;

	std::wstring utf16(static_cast<size_t>(wideLen), L'\0');
	const int converted = MultiByteToWideChar(CP_UTF8, 0, utf8Text, static_cast<int>(textLen), utf16.data(), wideLen);
	if (converted <= 0)
		return false;

	HWND destHwnd = ResolveKeyboardSubWindow(targetHwnd);
	if (destHwnd == nullptr)
		destHwnd = targetHwnd;

	const LPARAM lp = static_cast<LPARAM>(1u) | MessageFilterHook::kKeyMessageSig;
	for (int i = 0; i < converted; ++i)
	{
		PostMessageW(destHwnd, WM_CHAR, static_cast<WPARAM>(utf16[static_cast<size_t>(i)]), lp);
	}

	SessionState::IncrementSynthesizedEvents(static_cast<uint64_t>(converted));
	return true;
}

void InputSynthesizer::ReleaseAllHeldInputs() noexcept
{
	const uint32_t btnMask = SessionState::GetPressedMouseButtonsMask();
	for (int32_t contact = 0; contact <= 4; ++contact)
	{
		if ((btnMask & (1u << static_cast<uint32_t>(contact))) != 0u)
		{
			TouchUp(contact);
		}
	}

	const auto pressedKeys = FakeMouseKeyboard::GetPressedKeys();
	for (int vk : pressedKeys)
	{
		if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON ||
			vk == VK_XBUTTON1 || vk == VK_XBUTTON2)
		{
			FakeMouseKeyboard::ReceivedKeyPressOrRelease(vk, false);
			continue;
		}
		KeyUp(vk);
	}
}

} // namespace Proto
