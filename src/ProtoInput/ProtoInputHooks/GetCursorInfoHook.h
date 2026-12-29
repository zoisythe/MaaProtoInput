#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class GetCursorInfoHook final : public Hook
{
private:
	HookInfo hookInfo{};

public:
	const char* GetHookName() const override { return "Get Cursor Info"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
