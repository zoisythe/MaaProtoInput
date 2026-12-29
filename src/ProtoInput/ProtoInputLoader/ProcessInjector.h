#pragma once

#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <string>

namespace MaaLoader
{

std::string FormatHex32(uint32_t value);
std::string WideToUtf8(const std::wstring& wstr);

bool ResolveRuntimeDirectory(
	const wchar_t* runtimeDir,
	const void* addrInModule,
	std::filesystem::path& outDir,
	std::string& outErr);

bool TryCheckIsX64(DWORD pid, bool& outIs64, std::string& outErr);

HANDLE TryOpenExistingPipe(
	const std::wstring& pipeName,
	DWORD busyRetryMs,
	bool& outNotFound,
	std::string& outErr);

HANDLE WaitAndOpenPipe(
	const std::wstring& pipeName,
	DWORD timeoutMs,
	DWORD targetPid,
	std::string& outErr);

bool LaunchInjectorHelper(
	DWORD pid,
	const std::filesystem::path& runtimeDir,
	std::string& outErr);

} // namespace MaaLoader
