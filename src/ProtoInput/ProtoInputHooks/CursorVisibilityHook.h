#pragma once

#include <windows.h>
#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class CursorVisibilityHook final : public Hook
{
private:
	HookInfo hookInfoShowCursor{};
	HookInfo hookInfoSetCursor{};
	HookInfo hookInfoSetSystemCursor{};

public:
	const char* GetHookName() const override { return "Cursor Visibility"; }
	void InstallImpl() override;
	void UninstallImpl() override;

	static void ResetVirtualState(int initialCounter = 0) noexcept;
	static bool IsVirtualCursorVisible() noexcept;
	static HCURSOR GetVirtualCursorHandle() noexcept;
};

} // namespace Proto
