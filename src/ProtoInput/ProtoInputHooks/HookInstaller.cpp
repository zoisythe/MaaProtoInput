#include "InstallHooks.h"

#include <algorithm>
#include <mutex>
#include <vector>

namespace Proto
{

thread_local bool g_internalBypass = false;

namespace
{
std::vector<ULONG> g_aclThreads{};
std::vector<HOOK_TRACE_INFO> g_trackedHooks{};
std::mutex g_hookMutex{};

void RefreshACLLocked()
{
	ULONG* aclPtr = g_aclThreads.empty() ? nullptr : g_aclThreads.data();
	const ULONG aclCount = static_cast<ULONG>(g_aclThreads.size());

	for (auto& hook : g_trackedHooks)
	{
		LhSetExclusiveACL(aclPtr, aclCount, &hook);
	}
}

void RemoveTrackedHookLocked(const HOOK_TRACE_INFO& hook)
{
	g_trackedHooks.erase(
		std::remove_if(
			g_trackedHooks.begin(),
			g_trackedHooks.end(),
			[&](const HOOK_TRACE_INFO& item) { return item.Link == hook.Link; }),
		g_trackedHooks.end());
}
} // namespace

void AddThreadToACL(unsigned long threadID)
{
	std::lock_guard<std::mutex> lock(g_hookMutex);
	if (std::find(g_aclThreads.begin(), g_aclThreads.end(), static_cast<ULONG>(threadID)) == g_aclThreads.end())
	{
		g_aclThreads.push_back(static_cast<ULONG>(threadID));
		RefreshACLLocked();
	}
}

std::tuple<NTSTATUS, HookInfo> InstallHook(void* address, void* callback)
{
	if (address == nullptr || callback == nullptr)
	{
		return { static_cast<NTSTATUS>(0xC000000Du), HookInfo{} }; // STATUS_INVALID_PARAMETER
	}

	HOOK_TRACE_INFO hHook{ nullptr };
	const NTSTATUS result = LhInstallHook(address, callback, nullptr, &hHook);

	if (SUCCEEDED(result))
	{
		std::lock_guard<std::mutex> lock(g_hookMutex);
		g_trackedHooks.push_back(hHook);
		ULONG* aclPtr = g_aclThreads.empty() ? nullptr : g_aclThreads.data();
		const ULONG aclCount = static_cast<ULONG>(g_aclThreads.size());
		LhSetExclusiveACL(aclPtr, aclCount, &hHook);
		return { result, HookInfo{ true, hHook } };
	}

	return { result, HookInfo{} };
}

std::tuple<NTSTATUS, HookInfo> InstallNamedHook(LPCWSTR moduleName, LPCSTR procName, void* callback)
{
	if (moduleName == nullptr || procName == nullptr || callback == nullptr)
	{
		return { static_cast<NTSTATUS>(0xC000000Du), HookInfo{} };
	}

	HMODULE hModule = GetModuleHandleW(moduleName);
	if (hModule == nullptr)
	{
		return { static_cast<NTSTATUS>(0xC0000135u), HookInfo{} }; // STATUS_DLL_NOT_FOUND
	}

	FARPROC procAddr = GetProcAddress(hModule, procName);
	if (procAddr == nullptr)
	{
		return { static_cast<NTSTATUS>(0xC0000139u), HookInfo{} }; // STATUS_ENTRYPOINT_NOT_FOUND
	}

	return InstallHook(reinterpret_cast<void*>(procAddr), callback);
}

void UninstallHook(HookInfo* hookInfo)
{
	if (hookInfo == nullptr)
		return;

	HOOK_TRACE_INFO infoToUninstall{ nullptr };
	{
		std::lock_guard<std::mutex> lock(g_hookMutex);
		if (!hookInfo->hasHook)
			return;
		infoToUninstall = hookInfo->info;
		hookInfo->hasHook = false;
		hookInfo->info.Link = nullptr;
		RemoveTrackedHookLocked(infoToUninstall);
	}

	LhUninstallHook(&infoToUninstall);
}

void WaitForPendingHookRemovals()
{
	LhWaitForPendingRemovals();
}

} // namespace Proto
