#include "FakeMouseKeyboard.h"
#include "SessionState.h"

namespace Proto
{

std::atomic<int> FakeMouseKeyboard::s_mouseX{ 0 };
std::atomic<int> FakeMouseKeyboard::s_mouseY{ 0 };

std::atomic<bool> FakeMouseKeyboard::s_hasClipCursor{ false };
std::atomic<int> FakeMouseKeyboard::s_clipLeft{ 0 };
std::atomic<int> FakeMouseKeyboard::s_clipTop{ 0 };
std::atomic<int> FakeMouseKeyboard::s_clipRight{ 0 };
std::atomic<int> FakeMouseKeyboard::s_clipBottom{ 0 };

std::atomic<uint8_t> FakeMouseKeyboard::s_keysState[256]{};
std::atomic<uint8_t> FakeMouseKeyboard::s_asyncKeysState[256]{};

void FakeMouseKeyboard::Reset() noexcept
{
	s_mouseX.store(0, std::memory_order_relaxed);
	s_mouseY.store(0, std::memory_order_relaxed);
	s_hasClipCursor.store(false, std::memory_order_release);
	s_clipLeft.store(0, std::memory_order_relaxed);
	s_clipTop.store(0, std::memory_order_relaxed);
	s_clipRight.store(0, std::memory_order_relaxed);
	s_clipBottom.store(0, std::memory_order_relaxed);

	for (int i = 0; i < 256; ++i)
	{
		s_keysState[i].store(0u, std::memory_order_relaxed);
		s_asyncKeysState[i].store(0u, std::memory_order_relaxed);
	}
}

void FakeMouseKeyboard::ApplyClipConstraint(int& x, int& y) noexcept
{
	if (s_hasClipCursor.load(std::memory_order_acquire))
	{
		const int left = s_clipLeft.load(std::memory_order_relaxed);
		const int top = s_clipTop.load(std::memory_order_relaxed);
		const int right = s_clipRight.load(std::memory_order_relaxed);
		const int bottom = s_clipBottom.load(std::memory_order_relaxed);

		if (x < left) x = left;
		if (y < top) y = top;
		if (x > right) x = right;
		if (y > bottom) y = bottom;
	}
}

POINT FakeMouseKeyboard::GetMousePos() noexcept
{
	POINT pt{};
	pt.x = s_mouseX.load(std::memory_order_relaxed);
	pt.y = s_mouseY.load(std::memory_order_relaxed);
	return pt;
}

void FakeMouseKeyboard::SetMousePos(int x, int y) noexcept
{
	ApplyClipConstraint(x, y);
	s_mouseX.store(x, std::memory_order_relaxed);
	s_mouseY.store(y, std::memory_order_relaxed);
}

void FakeMouseKeyboard::AddMouseDelta(int dx, int dy) noexcept
{
	int x = s_mouseX.load(std::memory_order_relaxed) + dx;
	int y = s_mouseY.load(std::memory_order_relaxed) + dy;

	const int cw = SessionState::GetClientWidth();
	const int ch = SessionState::GetClientHeight();
	if (cw > 0 && ch > 0)
	{
		if (x < 0) x = 0;
		if (y < 0) y = 0;
		if (x >= cw) x = cw - 1;
		if (y >= ch) y = ch - 1;
	}

	ApplyClipConstraint(x, y);
	s_mouseX.store(x, std::memory_order_relaxed);
	s_mouseY.store(y, std::memory_order_relaxed);
}

void FakeMouseKeyboard::SetClipCursor(int clientLeft, int clientTop, int clientRight, int clientBottom) noexcept
{
	s_clipLeft.store(clientLeft, std::memory_order_relaxed);
	s_clipTop.store(clientTop, std::memory_order_relaxed);
	s_clipRight.store(clientRight, std::memory_order_relaxed);
	s_clipBottom.store(clientBottom, std::memory_order_relaxed);
	s_hasClipCursor.store(true, std::memory_order_release);
}

void FakeMouseKeyboard::RemoveClipCursor() noexcept
{
	s_hasClipCursor.store(false, std::memory_order_release);
}

bool FakeMouseKeyboard::GetClipCursor(int& clientLeft, int& clientTop, int& clientRight, int& clientBottom) noexcept
{
	if (!s_hasClipCursor.load(std::memory_order_acquire))
		return false;

	clientLeft = s_clipLeft.load(std::memory_order_relaxed);
	clientTop = s_clipTop.load(std::memory_order_relaxed);
	clientRight = s_clipRight.load(std::memory_order_relaxed);
	clientBottom = s_clipBottom.load(std::memory_order_relaxed);
	return true;
}

void FakeMouseKeyboard::ReceivedKeyPressOrRelease(int vkey, bool pressed) noexcept
{
	if (vkey < 0 || vkey >= 256)
		return;

	s_keysState[vkey].store(pressed ? 1u : 0u, std::memory_order_release);
	if (pressed)
	{
		s_asyncKeysState[vkey].store(1u, std::memory_order_release);
	}
}

void FakeMouseKeyboard::ClearAsyncKeyState(int vkey) noexcept
{
	if (vkey < 0 || vkey >= 256)
		return;

	s_asyncKeysState[vkey].store(0u, std::memory_order_release);
}

bool FakeMouseKeyboard::IsKeyStatePressed(int vkey) noexcept
{
	if (vkey < 0 || vkey >= 256)
		return false;

	auto down = [](int k) noexcept -> bool {
		return s_keysState[k].load(std::memory_order_acquire) != 0u;
	};

	if (vkey == VK_SHIFT)
		return down(VK_SHIFT) || down(VK_LSHIFT) || down(VK_RSHIFT);
	if (vkey == VK_CONTROL)
		return down(VK_CONTROL) || down(VK_LCONTROL) || down(VK_RCONTROL);
	if (vkey == VK_MENU)
		return down(VK_MENU) || down(VK_LMENU) || down(VK_RMENU);
	if (vkey == VK_LSHIFT)
		return down(VK_SHIFT) || down(VK_LSHIFT);
	if (vkey == VK_LCONTROL)
		return down(VK_CONTROL) || down(VK_LCONTROL);
	if (vkey == VK_LMENU)
		return down(VK_MENU) || down(VK_LMENU);

	return down(vkey);
}

bool FakeMouseKeyboard::IsAsyncKeyStatePressed(int vkey) noexcept
{
	if (vkey < 0 || vkey >= 256)
		return false;

	auto asyncDown = [](int k) noexcept -> bool {
		return s_asyncKeysState[k].load(std::memory_order_acquire) != 0u;
	};

	if (vkey == VK_SHIFT)
		return asyncDown(VK_SHIFT) || asyncDown(VK_LSHIFT) || asyncDown(VK_RSHIFT);
	if (vkey == VK_CONTROL)
		return asyncDown(VK_CONTROL) || asyncDown(VK_LCONTROL) || asyncDown(VK_RCONTROL);
	if (vkey == VK_MENU)
		return asyncDown(VK_MENU) || asyncDown(VK_LMENU) || asyncDown(VK_RMENU);
	if (vkey == VK_LSHIFT)
		return asyncDown(VK_SHIFT) || asyncDown(VK_LSHIFT);
	if (vkey == VK_LCONTROL)
		return asyncDown(VK_CONTROL) || asyncDown(VK_LCONTROL);
	if (vkey == VK_LMENU)
		return asyncDown(VK_MENU) || asyncDown(VK_LMENU);

	return asyncDown(vkey);
}

bool FakeMouseKeyboard::IsExtendedKey(int vkey) noexcept
{
	switch (vkey)
	{
	case VK_UP:
	case VK_DOWN:
	case VK_LEFT:
	case VK_RIGHT:
	case VK_HOME:
	case VK_END:
	case VK_PRIOR:
	case VK_NEXT:
	case VK_INSERT:
	case VK_DELETE:
	case VK_RCONTROL:
	case VK_RMENU:
	case VK_DIVIDE:
	case VK_NUMLOCK:
	case VK_SNAPSHOT:
	case VK_LWIN:
	case VK_RWIN:
	case VK_APPS:
	case VK_SEPARATOR:
		return true;
	default:
		return false;
	}
}

std::vector<int> FakeMouseKeyboard::GetPressedKeys() noexcept
{
	std::vector<int> keys;
	for (int vk = 1; vk < 256; ++vk)
	{
		if (s_keysState[vk].load(std::memory_order_acquire) != 0u)
		{
			keys.push_back(vk);
		}
	}
	return keys;
}

WPARAM FakeMouseKeyboard::GetMouseMkFlags() noexcept
{
	WPARAM flags = 0u;
	if (IsKeyStatePressed(VK_CONTROL))  flags |= MK_CONTROL;
	if (IsKeyStatePressed(VK_SHIFT))    flags |= MK_SHIFT;
	if (IsKeyStatePressed(VK_LBUTTON))  flags |= MK_LBUTTON;
	if (IsKeyStatePressed(VK_RBUTTON))  flags |= MK_RBUTTON;
	if (IsKeyStatePressed(VK_MBUTTON))  flags |= MK_MBUTTON;
	if (IsKeyStatePressed(VK_XBUTTON1)) flags |= MK_XBUTTON1;
	if (IsKeyStatePressed(VK_XBUTTON2)) flags |= MK_XBUTTON2;
	return flags;
}

} // namespace Proto
