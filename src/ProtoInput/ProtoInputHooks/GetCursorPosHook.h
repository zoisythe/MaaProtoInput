#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class GetCursorPosHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Get Cursor Position"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
