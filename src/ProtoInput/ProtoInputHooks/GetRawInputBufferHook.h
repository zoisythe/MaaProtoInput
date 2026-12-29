#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class GetRawInputBufferHook final : public Hook
{
private:
	HookInfo hookInfoBuf{};
	HookInfo hookInfoQueueStatus{};
	HookInfo hookInfoMsgWait{};

public:
	const char* GetHookName() const override { return "Get Raw Input Buffer"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
