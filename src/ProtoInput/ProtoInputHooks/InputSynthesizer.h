#pragma once

#include <windows.h>
#include <cstdint>

namespace Proto
{

class InputSynthesizer
{
public:
	static void Reset() noexcept;

	static bool MoveCursor(int32_t x, int32_t y) noexcept;
	static bool TouchDown(int32_t contact, int32_t x, int32_t y, int32_t pressure) noexcept;
	static bool TouchMove(int32_t contact, int32_t x, int32_t y, int32_t pressure) noexcept;
	static bool TouchUp(int32_t contact) noexcept;
	static bool Scroll(int32_t dx, int32_t dy) noexcept;
	static bool RelativeMove(int32_t dx, int32_t dy) noexcept;
	static bool KeyDown(int32_t vkCode) noexcept;
	static bool KeyUp(int32_t vkCode) noexcept;
	static bool InputText(const char* utf8Text, uint32_t textLen) noexcept;

	static void ReleaseAllHeldInputs() noexcept;
};

} // namespace Proto
