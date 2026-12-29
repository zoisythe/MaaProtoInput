#include "InputMsgTranslator.h"

#include <mutex>

namespace Proto
{

namespace
{
std::mutex g_pointerMutex;
uint32_t g_pointerButtonsMask = 0u;

constexpr WPARAM kPointerId = 0x0001u;
constexpr WPARAM kFlagInRange = 0x00020000u;
constexpr WPARAM kFlagInContact = 0x00040000u;
constexpr WPARAM kFlagFirstButton = 0x00100000u;
constexpr WPARAM kFlagSecondButton = 0x00200000u;
constexpr WPARAM kFlagThirdButton = 0x00400000u;
constexpr WPARAM kFlagFourthButton = 0x00800000u;
constexpr WPARAM kFlagFifthButton = 0x01000000u;
constexpr WPARAM kFlagPrimary = 0x20000000u;

WPARAM BuildPointerFlags(uint32_t mask) noexcept
{
	WPARAM wp = kPointerId | kFlagInRange | kFlagPrimary;
	if (mask != 0u)
	{
		wp |= kFlagInContact;
		if (mask & (1u << 0)) wp |= kFlagFirstButton;
		if (mask & (1u << 1)) wp |= kFlagSecondButton;
		if (mask & (1u << 2)) wp |= kFlagThirdButton;
		if (mask & (1u << 3)) wp |= kFlagFourthButton;
		if (mask & (1u << 4)) wp |= kFlagFifthButton;
	}
	return wp;
}
} // namespace

void InputMsgTranslator::Reset() noexcept
{
	std::lock_guard<std::mutex> lock(g_pointerMutex);
	g_pointerButtonsMask = 0u;
}

void InputMsgTranslator::PostPointerMove(HWND hwnd, POINT screenPt) noexcept
{
	if (hwnd == nullptr)
		return;

	WPARAM wp = 0u;
	{
		std::lock_guard<std::mutex> lock(g_pointerMutex);
		wp = BuildPointerFlags(g_pointerButtonsMask);
	}
	PostMessageW(hwnd, WM_POINTERUPDATE, wp, MAKELPARAM(screenPt.x, screenPt.y));
}

void InputMsgTranslator::PostPointerButton(HWND hwnd, int32_t contact, bool pressed, POINT screenPt) noexcept
{
	if (hwnd == nullptr || contact < 0 || contact > 4)
		return;

	UINT msg = WM_POINTERUPDATE;
	WPARAM wp = 0u;
	{
		std::lock_guard<std::mutex> lock(g_pointerMutex);
		const uint32_t prevMask = g_pointerButtonsMask;
		const uint32_t bit = (1u << static_cast<uint32_t>(contact));
		if (pressed)
			g_pointerButtonsMask |= bit;
		else
			g_pointerButtonsMask &= ~bit;

		if (pressed && prevMask == 0u)
			msg = WM_POINTERDOWN;
		else if (!pressed && g_pointerButtonsMask == 0u)
			msg = WM_POINTERUP;
		else
			msg = WM_POINTERUPDATE;

		wp = BuildPointerFlags(g_pointerButtonsMask);
	}

	PostMessageW(hwnd, msg, wp, MAKELPARAM(screenPt.x, screenPt.y));
}

void InputMsgTranslator::PostPointerWheel(HWND hwnd, int32_t delta, POINT screenPt) noexcept
{
	if (hwnd == nullptr || delta == 0)
		return;

	const WPARAM wp = MAKEWPARAM(static_cast<WORD>(kPointerId), static_cast<WORD>(static_cast<SHORT>(delta)));
	PostMessageW(hwnd, WM_POINTERWHEEL, wp, MAKELPARAM(screenPt.x, screenPt.y));
}

} // namespace Proto
