#include "CursorVisibilityHook.h"

#include <atomic>

#include "MaaProtoInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
std::atomic<bool> g_virtualCursorVisible{ true };
std::atomic<int> g_virtualShowCounter{ 0 };
std::atomic<HCURSOR> g_virtualCursorHandle{ nullptr };

int WINAPI Hook_ShowCursor(BOOL bShow)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_ProtectDesktopCursor))
		return ShowCursor(bShow);

	// NEVER call real ShowCursor(FALSE) while protecting desktop cursor!
	int counter = g_virtualShowCounter.load(std::memory_order_acquire);
	if (bShow != FALSE)
	{
		if (counter < 0)
			counter = 0;
		else if (counter < 32)
			++counter;
		g_virtualCursorVisible.store(true, std::memory_order_release);
	}
	else
	{
		if (counter >= 0)
			counter = -1;
		else if (counter > -32)
			--counter;
		g_virtualCursorVisible.store(false, std::memory_order_release);
	}
	g_virtualShowCounter.store(counter, std::memory_order_release);
	return g_virtualCursorVisible.load(std::memory_order_acquire) ? counter : -1;
}

HCURSOR WINAPI Hook_SetCursor(HCURSOR hCursor)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_ProtectDesktopCursor))
		return SetCursor(hCursor);

	g_virtualCursorHandle.store(hCursor, std::memory_order_release);
	if (hCursor == nullptr)
		g_virtualCursorVisible.store(false, std::memory_order_release);

	{
		ScopedInternalBypass bypass;
		SetCursor(LoadCursorW(nullptr, IDC_ARROW));
	}

	return hCursor;
}

BOOL WINAPI Hook_SetSystemCursor(HCURSOR hCursor, DWORD id)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_ProtectDesktopCursor))
		return SetSystemCursor(hCursor, id);

	constexpr DWORD kOcrNormal = 32512u; // OCR_NORMAL
	if (id == kOcrNormal)
	{
		g_virtualCursorHandle.store(hCursor, std::memory_order_release);
		g_virtualCursorVisible.store(hCursor != nullptr, std::memory_order_release);
	}

	return TRUE;
}
} // namespace

void CursorVisibilityHook::ResetVirtualState(int initialCounter) noexcept
{
	g_virtualShowCounter.store(initialCounter, std::memory_order_release);
	g_virtualCursorVisible.store(initialCounter >= 0, std::memory_order_release);
	g_virtualCursorHandle.store(nullptr, std::memory_order_release);
}

bool CursorVisibilityHook::IsVirtualCursorVisible() noexcept
{
	return g_virtualCursorVisible.load(std::memory_order_acquire);
}

HCURSOR CursorVisibilityHook::GetVirtualCursorHandle() noexcept
{
	return g_virtualCursorHandle.load(std::memory_order_acquire);
}

void CursorVisibilityHook::InstallImpl()
{
	hookInfoShowCursor = std::get<1>(InstallNamedHook(L"user32.dll", "ShowCursor", Hook_ShowCursor));
	hookInfoSetCursor = std::get<1>(InstallNamedHook(L"user32.dll", "SetCursor", Hook_SetCursor));
	hookInfoSetSystemCursor = std::get<1>(InstallNamedHook(L"user32.dll", "SetSystemCursor", Hook_SetSystemCursor));
}

void CursorVisibilityHook::UninstallImpl()
{
	UninstallHook(&hookInfoShowCursor);
	UninstallHook(&hookInfoSetCursor);
	UninstallHook(&hookInfoSetSystemCursor);
}

} // namespace Proto
