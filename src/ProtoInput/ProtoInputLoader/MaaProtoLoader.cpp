#include "MaaProtoInput.h"

#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "MaaProtoPipe.h"
#include "ProcessInjector.h"

namespace
{

thread_local std::string g_lastError{};

void SetLastErrorMsg(std::string msg)
{
	g_lastError = std::move(msg);
}

void ClearLastErrorMsg()
{
	g_lastError.clear();
}

struct Session
{
	std::mutex ioMutex{};
	HANDLE pipeHandle = INVALID_HANDLE_VALUE;
	DWORD targetPid = 0;
	HWND targetHwnd = nullptr;
	uint32_t nextSeq = 1u;
	bool connected = false;

	~Session()
	{
		ClosePipeUnlocked();
	}

	void ClosePipeUnlocked() noexcept
	{
		if (pipeHandle != INVALID_HANDLE_VALUE && pipeHandle != nullptr)
		{
			CloseHandle(pipeHandle);
			pipeHandle = INVALID_HANDLE_VALUE;
		}
		connected = false;
	}
};

std::mutex g_sessionsMutex{};
std::unordered_map<MaaProtoSessionHandle, std::shared_ptr<Session>> g_sessions{};
MaaProtoSessionHandle g_nextHandle = 1u;

std::shared_ptr<Session> LookupSession(MaaProtoSessionHandle handle)
{
	if (handle == 0)
	{
		SetLastErrorMsg("Invalid session handle (0).");
		return nullptr;
	}

	std::lock_guard<std::mutex> lock(g_sessionsMutex);
	auto it = g_sessions.find(handle);
	if (it == g_sessions.end())
	{
		SetLastErrorMsg("Unknown or detached session handle " + std::to_string(handle) + ".");
		return nullptr;
	}
	return it->second;
}

bool TransactLocked(
	Session& sess,
	MaaProtoPipe::RequestPacket& req,
	MaaProtoPipe::ResponsePacket& resp)
{
	if (!sess.connected || sess.pipeHandle == INVALID_HANDLE_VALUE || sess.pipeHandle == nullptr)
	{
		SetLastErrorMsg("Session pipe is not connected.");
		return false;
	}

	req.magic = MaaProtoPipe::kProtocolMagic;
	req.version = MaaProtoPipe::kProtocolVersion;
	req.seq = sess.nextSeq++;

	DWORD bytesWritten = 0;
	if (!WriteFile(sess.pipeHandle, &req, sizeof(req), &bytesWritten, nullptr) || bytesWritten != sizeof(req))
	{
		const DWORD err = GetLastError();
		sess.ClosePipeUnlocked();
		SetLastErrorMsg("Pipe WriteFile failed (Win32 error " + MaaLoader::FormatHex32(err) + ").");
		return false;
	}

	std::memset(&resp, 0, sizeof(resp));
	DWORD bytesRead = 0;
	if (!ReadFile(sess.pipeHandle, &resp, sizeof(resp), &bytesRead, nullptr) || bytesRead != sizeof(resp))
	{
		const DWORD err = GetLastError();
		sess.ClosePipeUnlocked();
		SetLastErrorMsg("Pipe ReadFile failed (Win32 error " + MaaLoader::FormatHex32(err) + ").");
		return false;
	}

	if (resp.magic != MaaProtoPipe::kProtocolMagic ||
		resp.version != MaaProtoPipe::kProtocolVersion ||
		resp.seq != req.seq)
	{
		sess.ClosePipeUnlocked();
		SetLastErrorMsg("Protocol mismatch or out-of-sequence response packet.");
		return false;
	}

	if (resp.status != MaaProtoPipe::StatusCode::Ok)
	{
		if (resp.error_utf8[0] != '\0')
			SetLastErrorMsg(std::string(resp.error_utf8));
		else
			SetLastErrorMsg("Hook server returned error status " + std::to_string(static_cast<uint32_t>(resp.status)) + ".");
		return false;
	}

	ClearLastErrorMsg();
	return true;
}

bool SendSimpleCommand(
	MaaProtoSessionHandle sessionHandle,
	MaaProtoPipe::RequestPacket& req,
	MaaProtoPipe::ResponsePacket* outResp = nullptr)
{
	auto sess = LookupSession(sessionHandle);
	if (!sess)
		return false;

	std::lock_guard<std::mutex> ioLock(sess->ioMutex);
	MaaProtoPipe::ResponsePacket resp{};
	if (!TransactLocked(*sess, req, resp))
		return false;

	if (outResp != nullptr)
		*outResp = resp;
	return true;
}

bool ValidateAndPackConfig(const MaaProtoConfig* config, MaaProtoPipe::WireConfig& outWire)
{
	MaaProtoConfig effective{};
	MaaProtoInput_GetDefaultConfig(&effective);

	if (config != nullptr)
	{
		if (config->struct_size != 0 && config->struct_size != sizeof(MaaProtoConfig))
		{
			SetLastErrorMsg("Invalid MaaProtoConfig::struct_size.");
			return false;
		}
		effective.flags = config->flags;
		effective.focus_loop_interval_ms = (config->focus_loop_interval_ms > 0) ? config->focus_loop_interval_ms : 50;
		effective.input_width = config->input_width;
		effective.input_height = config->input_height;
	}

	outWire.flags = effective.flags;
	outWire.focus_loop_interval_ms = effective.focus_loop_interval_ms;
	outWire.input_width = effective.input_width;
	outWire.input_height = effective.input_height;
	return true;
}

size_t NextUtf8ChunkLength(const char* data, size_t remaining, size_t maxBytes)
{
	if (remaining <= maxBytes)
		return remaining;

	size_t chunk = maxBytes;
	// Back up if landing on a UTF-8 continuation byte (10xxxxxx)
	while (chunk > 0 && (static_cast<unsigned char>(data[chunk]) & 0xC0u) == 0x80u)
	{
		--chunk;
	}
	return (chunk > 0) ? chunk : maxBytes;
}

} // namespace

extern "C"
{

MAAPROTO_API uint32_t MAAPROTO_CALL MaaProtoInput_GetAbiVersion(void)
{
	return MAAPROTO_INPUT_ABI_VERSION;
}

MAAPROTO_API void MAAPROTO_CALL MaaProtoInput_GetDefaultConfig(MaaProtoConfig* out_config)
{
	if (out_config == nullptr)
		return;

	out_config->struct_size = static_cast<uint32_t>(sizeof(MaaProtoConfig));
	out_config->flags = MaaProtoFlag_Default;
	out_config->focus_loop_interval_ms = 50;
	out_config->input_width = 0;
	out_config->input_height = 0;
}

MAAPROTO_API MaaProtoSessionHandle MAAPROTO_CALL
MaaProtoInput_AttachWindow(void* hwnd, const wchar_t* runtime_dir, const MaaProtoConfig* config)
{
	ClearLastErrorMsg();

	HWND targetHwnd = static_cast<HWND>(hwnd);
	if (targetHwnd == nullptr || !IsWindow(targetHwnd))
	{
		SetLastErrorMsg("Target HWND is null or not a valid window.");
		return 0;
	}

	DWORD targetPid = 0;
	GetWindowThreadProcessId(targetHwnd, &targetPid);
	if (targetPid == 0)
	{
		SetLastErrorMsg("Failed to retrieve process ID for target HWND.");
		return 0;
	}

	MaaProtoPipe::WireConfig wireCfg{};
	if (!ValidateAndPackConfig(config, wireCfg))
		return 0;

	std::filesystem::path resolvedDir;
	std::string errMsg;
	if (!MaaLoader::ResolveRuntimeDirectory(
			runtime_dir,
			reinterpret_cast<const void*>(&MaaProtoInput_AttachWindow),
			resolvedDir,
			errMsg))
	{
		SetLastErrorMsg(std::move(errMsg));
		return 0;
	}

	const std::wstring pipeName = MaaProtoPipe::BuildPipeName(static_cast<uint32_t>(targetPid));

	// Fast path: if hooks DLL is already injected, connect directly without running ProtoInputIJ32/64.exe
	bool pipeNotFound = false;
	HANDLE hPipe = MaaLoader::TryOpenExistingPipe(pipeName, 500, pipeNotFound, errMsg);
	if (hPipe == INVALID_HANDLE_VALUE)
	{
		if (!pipeNotFound)
		{
			SetLastErrorMsg(std::move(errMsg));
			return 0;
		}

		if (!MaaLoader::LaunchInjectorHelper(targetPid, resolvedDir, errMsg))
		{
			SetLastErrorMsg(std::move(errMsg));
			return 0;
		}

		hPipe = MaaLoader::WaitAndOpenPipe(pipeName, 8000, targetPid, errMsg);
		if (hPipe == INVALID_HANDLE_VALUE)
		{
			SetLastErrorMsg(std::move(errMsg));
			return 0;
		}
	}

	auto sess = std::make_shared<Session>();
	sess->pipeHandle = hPipe;
	sess->targetPid = targetPid;
	sess->targetHwnd = targetHwnd;
	sess->connected = true;

	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::ActivateSession;
	req.hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(targetHwnd));
	req.config = wireCfg;

	MaaProtoPipe::ResponsePacket resp{};
	{
		std::lock_guard<std::mutex> ioLock(sess->ioMutex);
		if (!TransactLocked(*sess, req, resp))
		{
			sess->ClosePipeUnlocked();
			return 0;
		}
	}

	std::lock_guard<std::mutex> lock(g_sessionsMutex);
	MaaProtoSessionHandle handle = g_nextHandle++;
	if (handle == 0)
		handle = g_nextHandle++;
	g_sessions.emplace(handle, std::move(sess));
	return handle;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_Detach(MaaProtoSessionHandle session)
{
	ClearLastErrorMsg();

	if (session == 0)
	{
		SetLastErrorMsg("Invalid session handle (0).");
		return 0;
	}

	std::shared_ptr<Session> sess;
	{
		std::lock_guard<std::mutex> lock(g_sessionsMutex);
		auto it = g_sessions.find(session);
		if (it == g_sessions.end())
		{
			SetLastErrorMsg("Unknown or already detached session handle " + std::to_string(session) + ".");
			return 0;
		}
		sess = std::move(it->second);
		g_sessions.erase(it);
	}

	std::lock_guard<std::mutex> ioLock(sess->ioMutex);
	bool ok = true;
	if (sess->connected && sess->pipeHandle != INVALID_HANDLE_VALUE)
	{
		MaaProtoPipe::RequestPacket req{};
		req.cmd = MaaProtoPipe::CmdType::DeactivateSession;
		MaaProtoPipe::ResponsePacket resp{};
		ok = TransactLocked(*sess, req, resp);
	}
	sess->ClosePipeUnlocked();
	return ok ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_IsConnected(MaaProtoSessionHandle session)
{
	auto sess = LookupSession(session);
	if (!sess)
		return 0u;

	std::lock_guard<std::mutex> ioLock(sess->ioMutex);
	if (!sess->connected || sess->pipeHandle == INVALID_HANDLE_VALUE)
		return 0u;

	if (sess->targetHwnd != nullptr && !IsWindow(sess->targetHwnd))
	{
		sess->ClosePipeUnlocked();
		return 0u;
	}

	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::Ping;
	MaaProtoPipe::ResponsePacket resp{};
	if (!TransactLocked(*sess, req, resp))
		return 0u;

	return resp.state.session_active != 0u ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_UpdateConfig(MaaProtoSessionHandle session, const MaaProtoConfig* config)
{
	ClearLastErrorMsg();
	if (config == nullptr)
	{
		SetLastErrorMsg("UpdateConfig received null config pointer.");
		return 0u;
	}

	MaaProtoPipe::WireConfig wireCfg{};
	if (!ValidateAndPackConfig(config, wireCfg))
		return 0u;

	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::UpdateConfig;
	req.config = wireCfg;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_GetStatus(MaaProtoSessionHandle session, MaaProtoStatus* out_status)
{
	ClearLastErrorMsg();
	if (out_status == nullptr)
	{
		SetLastErrorMsg("GetStatus received null out_status pointer.");
		return 0u;
	}

	if (out_status->struct_size != 0 && out_status->struct_size != sizeof(MaaProtoStatus))
	{
		SetLastErrorMsg("Invalid MaaProtoStatus::struct_size.");
		return 0u;
	}

	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::GetStatus;
	MaaProtoPipe::ResponsePacket resp{};
	if (!SendSimpleCommand(session, req, &resp))
		return 0u;

	out_status->struct_size = static_cast<uint32_t>(sizeof(MaaProtoStatus));
	out_status->connected = 1u;
	out_status->session_active = resp.state.session_active;
	out_status->raw_input_mouse_subscribed = resp.state.raw_input_mouse_subscribed;
	out_status->raw_input_keyboard_subscribed = resp.state.raw_input_keyboard_subscribed;
	out_status->target_pid = resp.state.target_pid;
	out_status->target_hwnd = resp.state.target_hwnd;
	out_status->client_width = resp.state.client_width;
	out_status->client_height = resp.state.client_height;
	out_status->physical_width = resp.state.physical_width;
	out_status->physical_height = resp.state.physical_height;
	out_status->virtual_mouse_x = resp.state.virtual_mouse_x;
	out_status->virtual_mouse_y = resp.state.virtual_mouse_y;
	out_status->pressed_mouse_buttons_mask = resp.state.pressed_mouse_buttons_mask;
	out_status->active_flags = resp.state.active_flags;
	out_status->synthesized_events_count = resp.state.synthesized_events_count;
	return 1u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_MoveCursor(MaaProtoSessionHandle session, int32_t x, int32_t y)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::MoveCursor;
	req.arg0 = x;
	req.arg1 = y;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL
MaaProtoInput_TouchDown(MaaProtoSessionHandle session, int32_t contact, int32_t x, int32_t y, int32_t pressure)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::TouchDown;
	req.arg0 = contact;
	req.arg1 = x;
	req.arg2 = y;
	req.arg3 = pressure;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL
MaaProtoInput_TouchMove(MaaProtoSessionHandle session, int32_t contact, int32_t x, int32_t y, int32_t pressure)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::TouchMove;
	req.arg0 = contact;
	req.arg1 = x;
	req.arg2 = y;
	req.arg3 = pressure;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_TouchUp(MaaProtoSessionHandle session, int32_t contact)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::TouchUp;
	req.arg0 = contact;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL
MaaProtoInput_Click(MaaProtoSessionHandle session, int32_t x, int32_t y, int32_t contact, int32_t hold_ms)
{
	if (!MaaProtoInput_TouchDown(session, contact, x, y, 1))
		return 0u;

	const DWORD hold = static_cast<DWORD>(hold_ms > 0 ? hold_ms : 25);
	Sleep(hold);

	return MaaProtoInput_TouchUp(session, contact);
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_Swipe(
	MaaProtoSessionHandle session,
	int32_t x1,
	int32_t y1,
	int32_t x2,
	int32_t y2,
	int32_t duration_ms,
	int32_t contact)
{
	if (!MaaProtoInput_TouchDown(session, contact, x1, y1, 1))
		return 0u;

	const int32_t dur = (duration_ms > 0) ? duration_ms : 16;
	const int32_t steps = std::max<int32_t>(1, dur / 8);
	const auto startTime = std::chrono::steady_clock::now();

	for (int32_t i = 1; i <= steps; ++i)
	{
		const auto targetTime = startTime + std::chrono::milliseconds((static_cast<int64_t>(dur) * i) / steps);
		const auto now = std::chrono::steady_clock::now();
		if (targetTime > now)
		{
			const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(targetTime - now).count();
			if (waitMs > 0)
				Sleep(static_cast<DWORD>(waitMs));
		}

		const double t = static_cast<double>(i) / static_cast<double>(steps);
		const int32_t curX = (i == steps) ? x2 : static_cast<int32_t>(std::lround(x1 + (x2 - x1) * t));
		const int32_t curY = (i == steps) ? y2 : static_cast<int32_t>(std::lround(y1 + (y2 - y1) * t));

		if (!MaaProtoInput_TouchMove(session, contact, curX, curY, 1))
		{
			const std::string savedErr = g_lastError;
			MaaProtoInput_TouchUp(session, contact);
			SetLastErrorMsg(savedErr);
			return 0u;
		}
	}

	return MaaProtoInput_TouchUp(session, contact);
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_Scroll(MaaProtoSessionHandle session, int32_t dx, int32_t dy)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::Scroll;
	req.arg0 = dx;
	req.arg1 = dy;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_RelativeMove(MaaProtoSessionHandle session, int32_t dx, int32_t dy)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::RelativeMove;
	req.arg0 = dx;
	req.arg1 = dy;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_KeyDown(MaaProtoSessionHandle session, int32_t vk_code)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::KeyDown;
	req.arg0 = vk_code;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_KeyUp(MaaProtoSessionHandle session, int32_t vk_code)
{
	MaaProtoPipe::RequestPacket req{};
	req.cmd = MaaProtoPipe::CmdType::KeyUp;
	req.arg0 = vk_code;
	return SendSimpleCommand(session, req) ? 1u : 0u;
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_ClickKey(MaaProtoSessionHandle session, int32_t vk_code, int32_t hold_ms)
{
	if (!MaaProtoInput_KeyDown(session, vk_code))
		return 0u;

	const DWORD hold = static_cast<DWORD>(hold_ms > 0 ? hold_ms : 25);
	Sleep(hold);

	return MaaProtoInput_KeyUp(session, vk_code);
}

MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_InputText(MaaProtoSessionHandle session, const char* utf8_text)
{
	ClearLastErrorMsg();
	if (utf8_text == nullptr)
	{
		SetLastErrorMsg("InputText received null utf8_text pointer.");
		return 0u;
	}

	const size_t totalLen = std::strlen(utf8_text);
	if (totalLen == 0)
	{
		auto sess = LookupSession(session);
		return sess ? 1u : 0u;
	}

	size_t offset = 0;
	while (offset < totalLen)
	{
		const size_t chunkLen = NextUtf8ChunkLength(
			utf8_text + offset,
			totalLen - offset,
			MaaProtoPipe::kMaxTextUtf8Bytes);

		MaaProtoPipe::RequestPacket req{};
		req.cmd = MaaProtoPipe::CmdType::InputText;
		req.text_len = static_cast<uint32_t>(chunkLen);
		std::memcpy(req.text_utf8, utf8_text + offset, chunkLen);

		if (!SendSimpleCommand(session, req))
			return 0u;

		offset += chunkLen;
	}

	return 1u;
}

MAAPROTO_API const char* MAAPROTO_CALL MaaProtoInput_GetLastError(void)
{
	return g_lastError.c_str();
}

} // extern "C"
