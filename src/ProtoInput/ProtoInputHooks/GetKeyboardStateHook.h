#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class GetKeyboardStateHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Get Keyboard State"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
