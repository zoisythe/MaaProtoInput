#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class GetRawInputDataHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Get Raw Input Data"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
