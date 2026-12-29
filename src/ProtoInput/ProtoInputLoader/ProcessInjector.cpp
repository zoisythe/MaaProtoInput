#include "ProcessInjector.h"

#include <algorithm>
#include <cstdio>
#include <easyhook.h>
#include <vector>

extern "C" NTSTATUS __declspec(dllexport) __stdcall HookCompleteInjection(void* InInfo)
{
	return HookCompleteInjectionImpl(InInfo);
}

namespace MaaLoader
{

namespace
{
std::string DescribeEasyHookExitCode(DWORD exitCode, DWORD pid, bool stealth)
{
	const char* method = stealth ? "EasyHook Stealth Runtime" : "EasyHook Runtime";
	switch (exitCode)
	{
	case 0xC00000F2u: // STATUS_INVALID_PARAMETER_4
	case 0xC00000F3u: // STATUS_INVALID_PARAMETER_5
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": required proxy/hook DLL could not be found (" + FormatHex32(exitCode) + ").";
	case 0xC0009898u: // STATUS_WOW_ASSERTION
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": 32/64-bit architecture mismatch (" + FormatHex32(exitCode) + ").";
	case 0xC0000225u: // STATUS_NOT_FOUND
		return std::string(method) + " failed: target process PID " + std::to_string(pid) +
			" was not found (" + FormatHex32(exitCode) + ").";
	case 0xC0000022u: // STATUS_ACCESS_DENIED
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": STATUS_ACCESS_DENIED (" + FormatHex32(exitCode) +
			"). Target denied OpenProcess or remote thread creation (try running as Administrator, or target is protected).";
	case 0xC0000712u: // STATUS_PROCESS_IS_PROTECTED
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": STATUS_PROCESS_IS_PROTECTED (" + FormatHex32(exitCode) +
			"). Target process memory access is blocked by kernel protection/anti-cheat.";
	case 0xC0000604u: // STATUS_DYNAMIC_CODE_BLOCKED
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": STATUS_DYNAMIC_CODE_BLOCKED (" + FormatHex32(exitCode) +
			"). Target process has Arbitrary Code Guard (ACG) enabled.";
	case 0xC00000BBu: // STATUS_NOT_SUPPORTED
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": STATUS_NOT_SUPPORTED (" + FormatHex32(exitCode) +
			"). Unable to find an active thread to hijack in target process.";
	case 0xFFFFFFFFu:
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			": injector subprocess returned -1 (invalid command-line arguments).";
	default:
		return std::string(method) + " failed for PID " + std::to_string(pid) +
			" with NTSTATUS/exit code " + FormatHex32(exitCode) + ".";
	}
}

bool ConfigureMessagePipe(HANDLE hPipe, std::string& outErr)
{
	DWORD mode = PIPE_READMODE_MESSAGE;
	if (!SetNamedPipeHandleState(hPipe, &mode, nullptr, nullptr))
	{
		const DWORD err = GetLastError();
		outErr = "SetNamedPipeHandleState(PIPE_READMODE_MESSAGE) failed (Win32 error " + FormatHex32(err) + ").";
		return false;
	}
	return true;
}

bool RunInjectorOnce(
	const std::filesystem::path& injectorPath,
	const std::filesystem::path& runtimeDir,
	DWORD pid,
	bool stealth,
	DWORD& outExitCode,
	std::string& outErr)
{
	outExitCode = 1;

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};

	std::wstring cmdLine = std::to_wstring(pid) + (stealth ? L" 1" : L" 0");
	std::wstring appPath = injectorPath.wstring();
	std::wstring workDir = runtimeDir.wstring();

	const BOOL created = CreateProcessW(
		appPath.c_str(),
		cmdLine.data(),
		nullptr,
		nullptr,
		FALSE,
		CREATE_NO_WINDOW,
		nullptr,
		workDir.empty() ? nullptr : workDir.c_str(),
		&si,
		&pi);

	if (!created)
	{
		const DWORD err = GetLastError();
		outErr = "Failed to launch injector helper \"" + WideToUtf8(appPath) +
			"\" (Win32 error " + FormatHex32(err) + ").";
		return false;
	}

	const DWORD waitRes = WaitForSingleObject(pi.hProcess, 15000);
	if (waitRes != WAIT_OBJECT_0)
	{
		TerminateProcess(pi.hProcess, 1);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		outErr = "Timed out (15000 ms) waiting for injector helper \"" + WideToUtf8(appPath) +
			"\" on PID " + std::to_string(pid) + ".";
		return false;
	}

	GetExitCodeProcess(pi.hProcess, &outExitCode);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);

	if (outExitCode != 0)
	{
		outErr = DescribeEasyHookExitCode(outExitCode, pid, stealth);
		return false;
	}

	return true;
}
} // namespace

std::string FormatHex32(uint32_t value)
{
	char buf[16]{};
	std::snprintf(buf, sizeof(buf), "0x%08X", value);
	return std::string(buf);
}

std::string WideToUtf8(const std::wstring& wstr)
{
	if (wstr.empty())
		return {};

	const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
	if (needed <= 0)
		return {};

	std::string out(static_cast<size_t>(needed), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), out.data(), needed, nullptr, nullptr);
	return out;
}

bool ResolveRuntimeDirectory(
	const wchar_t* runtimeDir,
	const void* addrInModule,
	std::filesystem::path& outDir,
	std::string& outErr)
{
	if (runtimeDir != nullptr && runtimeDir[0] != L'\0')
	{
		outDir = std::filesystem::path(runtimeDir);
		return true;
	}

	HMODULE hSelf = nullptr;
	if (!GetModuleHandleExW(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(addrInModule),
			&hSelf) || hSelf == nullptr)
	{
		const DWORD err = GetLastError();
		outErr = "Failed to resolve ProtoInputLoader module handle (Win32 error " + FormatHex32(err) + ").";
		return false;
	}

	std::vector<wchar_t> buf(1024, L'\0');
	while (true)
	{
		const DWORD len = GetModuleFileNameW(hSelf, buf.data(), static_cast<DWORD>(buf.size()));
		if (len == 0)
		{
			const DWORD err = GetLastError();
			outErr = "GetModuleFileNameW failed (Win32 error " + FormatHex32(err) + ").";
			return false;
		}
		if (len < buf.size() - 1)
		{
			outDir = std::filesystem::path(std::wstring(buf.data(), len)).parent_path();
			return true;
		}
		if (buf.size() >= 32768)
		{
			outErr = "Module path exceeds maximum length.";
			return false;
		}
		buf.resize(buf.size() * 2, L'\0');
	}
}

bool TryCheckIsX64(DWORD pid, bool& outIs64, std::string& outErr)
{
	SYSTEM_INFO systemInfo{};
	GetNativeSystemInfo(&systemInfo);

	HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (hProcess == nullptr)
	{
		const DWORD err = GetLastError();
		if (err == ERROR_INVALID_PARAMETER)
		{
			outErr = "Target process PID " + std::to_string(pid) + " does not exist or has already exited.";
		}
		else if (err == ERROR_ACCESS_DENIED)
		{
			outErr = "Cannot query target process PID " + std::to_string(pid) +
				" (ERROR_ACCESS_DENIED). Try running as Administrator, or target is protected.";
		}
		else
		{
			outErr = "OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION) failed for PID " + std::to_string(pid) +
				" (Win32 error " + FormatHex32(err) + ").";
		}
		return false;
	}

	BOOL isWow64 = FALSE;
	const BOOL ok = IsWow64Process(hProcess, &isWow64);
	const DWORD err = ok ? 0 : GetLastError();
	CloseHandle(hProcess);

	if (!ok)
	{
		outErr = "IsWow64Process failed for PID " + std::to_string(pid) +
			" (Win32 error " + FormatHex32(err) + ").";
		return false;
	}

	const bool is32 = (isWow64 != FALSE) ||
		(systemInfo.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL);
	outIs64 = !is32;
	return true;
}

HANDLE TryOpenExistingPipe(
	const std::wstring& pipeName,
	DWORD busyRetryMs,
	bool& outNotFound,
	std::string& outErr)
{
	outNotFound = false;
	const ULONGLONG startTick = GetTickCount64();

	while (true)
	{
		HANDLE hPipe = CreateFileW(
			pipeName.c_str(),
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr);

		if (hPipe != INVALID_HANDLE_VALUE)
		{
			if (!ConfigureMessagePipe(hPipe, outErr))
			{
				CloseHandle(hPipe);
				return INVALID_HANDLE_VALUE;
			}
			return hPipe;
		}

		const DWORD err = GetLastError();
		if (err == ERROR_FILE_NOT_FOUND)
		{
			outNotFound = true;
			return INVALID_HANDLE_VALUE;
		}

		if (err == ERROR_PIPE_BUSY)
		{
			const ULONGLONG elapsed = GetTickCount64() - startTick;
			if (elapsed >= busyRetryMs)
			{
				outErr = "Pipe \"" + WideToUtf8(pipeName) + "\" is busy (another session may already be attached).";
				return INVALID_HANDLE_VALUE;
			}
			const DWORD remaining = static_cast<DWORD>(busyRetryMs - elapsed);
			WaitNamedPipeW(pipeName.c_str(), std::min<DWORD>(remaining, 100u));
			continue;
		}

		outErr = "Failed to open pipe \"" + WideToUtf8(pipeName) + "\" (Win32 error " + FormatHex32(err) + ").";
		return INVALID_HANDLE_VALUE;
	}
}

HANDLE WaitAndOpenPipe(
	const std::wstring& pipeName,
	DWORD timeoutMs,
	DWORD targetPid,
	std::string& outErr)
{
	HANDLE hTargetProc = OpenProcess(SYNCHRONIZE, FALSE, targetPid);
	const ULONGLONG startTick = GetTickCount64();

	while (true)
	{
		HANDLE hPipe = CreateFileW(
			pipeName.c_str(),
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr);

		if (hPipe != INVALID_HANDLE_VALUE)
		{
			if (hTargetProc != nullptr)
				CloseHandle(hTargetProc);

			if (!ConfigureMessagePipe(hPipe, outErr))
			{
				CloseHandle(hPipe);
				return INVALID_HANDLE_VALUE;
			}
			return hPipe;
		}

		const DWORD err = GetLastError();
		const ULONGLONG elapsed = GetTickCount64() - startTick;
		if (elapsed >= timeoutMs)
		{
			if (hTargetProc != nullptr)
				CloseHandle(hTargetProc);

			outErr = "Timed out (" + std::to_string(timeoutMs) + " ms) waiting for hook pipe \"" +
				WideToUtf8(pipeName) + "\" (last Win32 error " + FormatHex32(err) + ").";
			return INVALID_HANDLE_VALUE;
		}

		if (hTargetProc != nullptr && WaitForSingleObject(hTargetProc, 0) == WAIT_OBJECT_0)
		{
			CloseHandle(hTargetProc);
			outErr = "Target process (PID " + std::to_string(targetPid) +
				") exited before ProtoInputHooks pipe became ready.";
			return INVALID_HANDLE_VALUE;
		}

		if (err == ERROR_PIPE_BUSY)
		{
			const DWORD remaining = static_cast<DWORD>(timeoutMs - elapsed);
			WaitNamedPipeW(pipeName.c_str(), std::min<DWORD>(remaining, 100u));
		}
		else if (err == ERROR_FILE_NOT_FOUND)
		{
			Sleep(25);
		}
		else
		{
			if (hTargetProc != nullptr)
				CloseHandle(hTargetProc);
			outErr = "Failed to connect to hook pipe \"" + WideToUtf8(pipeName) +
				"\" (Win32 error " + FormatHex32(err) + ").";
			return INVALID_HANDLE_VALUE;
		}
	}
}

bool LaunchInjectorHelper(
	DWORD pid,
	const std::filesystem::path& runtimeDir,
	std::string& outErr)
{
	bool is64 = false;
	if (!TryCheckIsX64(pid, is64, outErr))
		return false;

	const auto injectorPath = runtimeDir / (is64 ? L"ProtoInputIJ64.exe" : L"ProtoInputIJ32.exe");
	const auto hookDllPath = runtimeDir / (is64 ? L"ProtoInputHooks64.dll" : L"ProtoInputHooks32.dll");
	const auto proxyDllPath = runtimeDir / (is64 ? L"ProtoInputIJP64.dll" : L"ProtoInputIJP32.dll");

	std::error_code ec;
	if (!std::filesystem::exists(injectorPath, ec))
	{
		outErr = "Injector helper executable not found: " + WideToUtf8(injectorPath.wstring());
		return false;
	}
	if (!std::filesystem::exists(hookDllPath, ec))
	{
		outErr = "Hook DLL not found: " + WideToUtf8(hookDllPath.wstring());
		return false;
	}
	if (!std::filesystem::exists(proxyDllPath, ec))
	{
		outErr = "Injector proxy DLL not found: " + WideToUtf8(proxyDllPath.wstring());
		return false;
	}

	DWORD exitCode = 1;
	std::string firstErr;
	if (RunInjectorOnce(injectorPath, runtimeDir, pid, false, exitCode, firstErr))
		return true;

	// If normal remote-thread injection failed for non-fatal-config reasons, try stealth fallback
	const bool shouldTryStealth =
		exitCode != 0xC0000225u && // STATUS_NOT_FOUND
		exitCode != 0xC0009898u && // STATUS_WOW_ASSERTION
		exitCode != 0xC00000F2u && // STATUS_INVALID_PARAMETER_4
		exitCode != 0xC00000F3u && // STATUS_INVALID_PARAMETER_5
		exitCode != 0xFFFFFFFFu;

	if (shouldTryStealth)
	{
		DWORD stealthExitCode = 1;
		std::string stealthErr;
		if (RunInjectorOnce(injectorPath, runtimeDir, pid, true, stealthExitCode, stealthErr))
			return true;

		outErr = firstErr + " (Stealth fallback also failed: " + stealthErr + ")";
		return false;
	}

	outErr = firstErr;
	return false;
}

} // namespace MaaLoader
