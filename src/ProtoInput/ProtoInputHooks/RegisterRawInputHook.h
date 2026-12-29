#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class RegisterRawInputHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Register Raw Input"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
