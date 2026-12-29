#pragma once

#include <windows.h>
#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class WndProcHook final : public Hook
{
private:
	HookInfo hookInfoSetWindowLongW{};
	HookInfo hookInfoSetWindowLongA{};
	HookInfo hookInfoDefWindowProcW{};
	HookInfo hookInfoDefWindowProcA{};
#ifdef _WIN64
	HookInfo hookInfoSetWindowLongPtrW{};
	HookInfo hookInfoSetWindowLongPtrA{};
#endif

public:
	const char* GetHookName() const override { return "WndProc Subclass & SetWindowLong"; }
	void InstallImpl() override;
	void UninstallImpl() override;

	static bool AttachSubclass(HWND hwnd) noexcept;
	static void DetachSubclass(HWND hwnd) noexcept;
	static void NotifyConfigUpdated(HWND hwnd, bool fakeFocusNewlyEnabled) noexcept;
	static HWND GetSubclassedHwnd() noexcept;
};

} // namespace Proto
