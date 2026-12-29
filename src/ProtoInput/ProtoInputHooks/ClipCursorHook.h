#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class ClipCursorHook final : public Hook
{
private:
	HookInfo hookInfoClipCursor{};
	HookInfo hookInfoGetClipCursor{};

public:
	const char* GetHookName() const override { return "Clip Cursor"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
