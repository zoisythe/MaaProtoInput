#pragma once

#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class FocusHook final : public Hook
{
private:
	HookInfo hookInfoGetForegroundWindow{};
	HookInfo hookInfoWindowFromPoint{};
	HookInfo hookInfoGetActiveWindow{};
	HookInfo hookInfoIsWindowEnabled{};
	HookInfo hookInfoGetFocus{};
	HookInfo hookInfoGetCapture{};
	HookInfo hookInfoSetCapture{};
	HookInfo hookInfoReleaseCapture{};
	HookInfo hookInfoSetActiveWindow{};
	HookInfo hookInfoSetFocus{};
	HookInfo hookInfoSetForegroundWindow{};

public:
	const char* GetHookName() const override { return "Focus"; }
	void InstallImpl() override;
	void UninstallImpl() override;

	static void ResetCaptureState() noexcept;
};

} // namespace Proto
