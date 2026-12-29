#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class GetAsyncKeyStateHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Get Async Key State"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
