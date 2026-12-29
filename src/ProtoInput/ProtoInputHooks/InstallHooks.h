#pragma once

#include <windows.h>
#include <easyhook.h>
#include <cstdint>
#include <tuple>
#include <vector>

namespace Proto
{

struct HookInfo
{
	bool hasHook = false;
	HOOK_TRACE_INFO info{ nullptr };
};

extern thread_local bool g_internalBypass;

class ScopedInternalBypass
{
private:
	bool prevState;

public:
	ScopedInternalBypass() noexcept
		: prevState(g_internalBypass)
	{
		g_internalBypass = true;
	}

	~ScopedInternalBypass() noexcept
	{
		g_internalBypass = prevState;
	}

	ScopedInternalBypass(const ScopedInternalBypass&) = delete;
	ScopedInternalBypass& operator=(const ScopedInternalBypass&) = delete;
};

void AddThreadToACL(unsigned long threadID);

std::tuple<NTSTATUS, HookInfo> InstallHook(void* address, void* callback);
std::tuple<NTSTATUS, HookInfo> InstallNamedHook(LPCWSTR moduleName, LPCSTR procName, void* callback);

template <typename Fn>
inline std::tuple<NTSTATUS, HookInfo> InstallNamedHook(LPCWSTR moduleName, LPCSTR procName, Fn* callback)
{
	return InstallNamedHook(moduleName, procName, reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(callback)));
}

void UninstallHook(HookInfo* hookInfo);
void WaitForPendingHookRemovals();

} // namespace Proto
