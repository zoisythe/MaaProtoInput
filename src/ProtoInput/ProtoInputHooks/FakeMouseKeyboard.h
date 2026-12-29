#pragma once

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <vector>

namespace Proto
{

class FakeMouseKeyboard
{
private:
	static std::atomic<int> s_mouseX;
	static std::atomic<int> s_mouseY;

	static std::atomic<bool> s_hasClipCursor;
	static std::atomic<int> s_clipLeft;
	static std::atomic<int> s_clipTop;
	static std::atomic<int> s_clipRight;
	static std::atomic<int> s_clipBottom;

	static std::atomic<uint8_t> s_keysState[256];
	static std::atomic<uint8_t> s_asyncKeysState[256];

	static void ApplyClipConstraint(int& x, int& y) noexcept;

public:
	static void Reset() noexcept;

	static POINT GetMousePos() noexcept;
	static void SetMousePos(int x, int y) noexcept;
	static void AddMouseDelta(int dx, int dy) noexcept;

	static void SetClipCursor(int clientLeft, int clientTop, int clientRight, int clientBottom) noexcept;
	static void RemoveClipCursor() noexcept;
	static bool GetClipCursor(int& clientLeft, int& clientTop, int& clientRight, int& clientBottom) noexcept;

	static void ReceivedKeyPressOrRelease(int vkey, bool pressed) noexcept;
	static void ClearAsyncKeyState(int vkey) noexcept;
	static bool IsKeyStatePressed(int vkey) noexcept;
	static bool IsAsyncKeyStatePressed(int vkey) noexcept;
	static bool IsExtendedKey(int vkey) noexcept;

	static std::vector<int> GetPressedKeys() noexcept;

	static WPARAM GetMouseMkFlags() noexcept;
};

} // namespace Proto
