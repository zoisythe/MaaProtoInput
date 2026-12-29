#pragma once

#include <windows.h>
#include <cstdint>

namespace Proto
{

class InputMsgTranslator
{
public:
	static void Reset() noexcept;
	static void PostPointerMove(HWND hwnd, POINT screenPt) noexcept;
	static void PostPointerButton(HWND hwnd, int32_t contact, bool pressed, POINT screenPt) noexcept;
	static void PostPointerWheel(HWND hwnd, int32_t delta, POINT screenPt) noexcept;
};

} // namespace Proto
