#pragma once

#include <windows.h>
#include "Hook.h"
#include "InstallHooks.h"

namespace Proto
{

class MessageFilterHook final : public Hook
{
private:
	HookInfo hookInfoGetMessageW{};
	HookInfo hookInfoGetMessageA{};
	HookInfo hookInfoPeekMessageW{};
	HookInfo hookInfoPeekMessageA{};

public:
	static constexpr WPARAM kMouseMessageSig = static_cast<WPARAM>(0x10000000u);
	static constexpr WPARAM kWheelMessageSig = static_cast<WPARAM>(0x8000u);
	static constexpr LPARAM kKeyMessageSig = static_cast<LPARAM>(1u) << 28;

	const char* GetHookName() const override { return "Message Filter"; }
	void InstallImpl() override;
	void UninstallImpl() override;
};

} // namespace Proto
