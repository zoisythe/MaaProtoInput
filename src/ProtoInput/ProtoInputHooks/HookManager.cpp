#include "HookManager.h"

#include "ClipCursorHook.h"
#include "CursorVisibilityHook.h"
#include "FocusHook.h"
#include "GetAsyncKeyStateHook.h"
#include "GetCursorInfoHook.h"
#include "GetCursorPosHook.h"
#include "GetKeyStateHook.h"
#include "GetKeyboardStateHook.h"
#include "GetRawInputBufferHook.h"
#include "GetRawInputDataHook.h"
#include "InstallHooks.h"
#include "MessageFilterHook.h"
#include "RegisterRawInputHook.h"
#include "SetCursorPosHook.h"
#include "WndProcHook.h"

namespace Proto
{

HookManager& HookManager::Instance()
{
	static HookManager instance;
	return instance;
}

HookManager::HookManager()
{
	hooks.push_back(std::make_unique<RegisterRawInputHook>());
	hooks.push_back(std::make_unique<GetRawInputDataHook>());
	hooks.push_back(std::make_unique<GetRawInputBufferHook>());
	hooks.push_back(std::make_unique<MessageFilterHook>());
	hooks.push_back(std::make_unique<GetCursorPosHook>());
	hooks.push_back(std::make_unique<SetCursorPosHook>());
	hooks.push_back(std::make_unique<GetCursorInfoHook>());
	hooks.push_back(std::make_unique<GetKeyStateHook>());
	hooks.push_back(std::make_unique<GetAsyncKeyStateHook>());
	hooks.push_back(std::make_unique<GetKeyboardStateHook>());
	hooks.push_back(std::make_unique<CursorVisibilityHook>());
	hooks.push_back(std::make_unique<ClipCursorHook>());
	hooks.push_back(std::make_unique<FocusHook>());
	hooks.push_back(std::make_unique<WndProcHook>());
}

void HookManager::InstallAllHooks()
{
	auto& mgr = Instance();
	for (auto& hook : mgr.hooks)
	{
		hook->Install();
	}
}

void HookManager::UninstallAllHooks()
{
	auto& mgr = Instance();
	for (auto it = mgr.hooks.rbegin(); it != mgr.hooks.rend(); ++it)
	{
		(*it)->Uninstall();
	}
	WaitForPendingHookRemovals();
}

} // namespace Proto
