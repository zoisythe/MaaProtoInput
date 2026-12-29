#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class SetCursorPosHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Set Cursor Position"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
