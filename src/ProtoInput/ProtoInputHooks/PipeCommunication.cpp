#include "PipeCommunication.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>

#include "CursorVisibilityHook.h"
#include "FakeMouseKeyboard.h"
#include "FocusHook.h"
#include "FocusMessageLoop.h"
#include "HookManager.h"
#include "InputMsgTranslator.h"
#include "InputSynthesizer.h"
#include "InstallHooks.h"
#include "MaaProtoInput.h"
#include "MaaProtoPipe.h"
#include "RawInput.h"
#include "SessionState.h"
#include "WndProcHook.h"

namespace Proto
{

namespace
{
void SetResponseError(MaaProtoPipe::ResponsePacket& resp, const char* msg) noexcept
{
	if (msg == nullptr)
	{
		resp.error_utf8[0] = '\0';
		return;
	}
	std::snprintf(resp.error_utf8, sizeof(resp.error_utf8), "%s", msg);
}

void DeactivateSession() noexcept
{
	if (!SessionState::IsActive())
		return;

	HWND targetHwnd = SessionState::GetTargetHwnd();

	FocusMessageLoop::PauseMessageLoop();

	if (targetHwnd != nullptr && IsWindow(targetHwnd))
	{
		InputSynthesizer::ReleaseAllHeldInputs();
	}

	WndProcHook::DetachSubclass(targetHwnd);

	SessionState::ResetForDeactivation();

	RawInput::RestoreAfterDeactivation();

	HookManager::UninstallAllHooks();

	FakeMouseKeyboard::Reset();
	InputMsgTranslator::Reset();
	FocusHook::ResetCaptureState();
	CursorVisibilityHook::ResetVirtualState(0);
	InputSynthesizer::Reset();
}

void ActivateSession(HWND hwnd, const MaaProtoPipe::WireConfig& cfg, MaaProtoPipe::ResponsePacket& resp) noexcept
{
	if (hwnd == nullptr || !IsWindow(hwnd))
	{
		resp.status = MaaProtoPipe::StatusCode::InvalidWindow;
		SetResponseError(resp, "Target HWND is null or not a valid window.");
		SessionState::PopulateWireStatus(resp.state);
		return;
	}

	DWORD windowPid = 0;
	GetWindowThreadProcessId(hwnd, &windowPid);
	if (windowPid != GetCurrentProcessId())
	{
		resp.status = MaaProtoPipe::StatusCode::InvalidWindow;
		SetResponseError(resp, "Target HWND does not belong to this process.");
		SessionState::PopulateWireStatus(resp.state);
		return;
	}

	if (SessionState::IsActive())
	{
		DeactivateSession();
	}

	FakeMouseKeyboard::Reset();
	InputMsgTranslator::Reset();
	FocusHook::ResetCaptureState();
	CursorVisibilityHook::ResetVirtualState(0);
	InputSynthesizer::Reset();
	SessionState::ResetSynthesizedEventsCount();

	SessionState::SetTargetHwnd(hwnd);
	SessionState::ApplyConfig(cfg);
	SessionState::RefreshGeometry(hwnd);

	RawInput::SnapshotAndTakeover(hwnd);
	HookManager::InstallAllHooks();

	SessionState::SetActive(true);

	if (!WndProcHook::AttachSubclass(hwnd))
	{
		DeactivateSession();
		resp.status = MaaProtoPipe::StatusCode::InternalError;
		SetResponseError(resp, "Failed to subclass target window WndProc.");
		SessionState::PopulateWireStatus(resp.state);
		return;
	}

	if (SessionState::HasFlag(MaaProtoFlag_FocusMessageLoop))
	{
		FocusMessageLoop::StartMessageLoop(SessionState::GetFocusLoopIntervalMs());
	}

	resp.status = MaaProtoPipe::StatusCode::Ok;
	SessionState::PopulateWireStatus(resp.state);
}

void UpdateSessionConfig(const MaaProtoPipe::WireConfig& cfg, MaaProtoPipe::ResponsePacket& resp) noexcept
{
	if (!SessionState::IsActive())
	{
		resp.status = MaaProtoPipe::StatusCode::NotActive;
		SetResponseError(resp, "Session is not active.");
		SessionState::PopulateWireStatus(resp.state);
		return;
	}

	const uint32_t oldFlags = SessionState::GetFlags();
	SessionState::ApplyConfig(cfg);
	const uint32_t newFlags = SessionState::GetFlags();

	const bool fakeFocusNewlyEnabled =
		((oldFlags & MaaProtoFlag_FakeFocus) == 0u) && ((newFlags & MaaProtoFlag_FakeFocus) != 0u);
	const bool protectCursorChanged =
		((oldFlags & MaaProtoFlag_ProtectDesktopCursor) != (newFlags & MaaProtoFlag_ProtectDesktopCursor));

	if (protectCursorChanged || fakeFocusNewlyEnabled)
	{
		WndProcHook::NotifyConfigUpdated(SessionState::GetTargetHwnd(), fakeFocusNewlyEnabled);
	}

	if ((newFlags & MaaProtoFlag_FakeClipCursor) == 0u)
	{
		FakeMouseKeyboard::RemoveClipCursor();
	}

	if ((newFlags & MaaProtoFlag_FocusMessageLoop) != 0u)
	{
		FocusMessageLoop::StartMessageLoop(SessionState::GetFocusLoopIntervalMs());
	}
	else
	{
		FocusMessageLoop::PauseMessageLoop();
	}

	resp.status = MaaProtoPipe::StatusCode::Ok;
	SessionState::PopulateWireStatus(resp.state);
}

bool ValidateActiveTargetWindow(MaaProtoPipe::ResponsePacket& resp) noexcept
{
	if (!SessionState::IsActive())
	{
		resp.status = MaaProtoPipe::StatusCode::NotActive;
		SetResponseError(resp, "Session is not active.");
		SessionState::PopulateWireStatus(resp.state);
		return false;
	}

	HWND hwnd = SessionState::GetTargetHwnd();
	if (hwnd == nullptr || !IsWindow(hwnd))
	{
		DeactivateSession();
		resp.status = MaaProtoPipe::StatusCode::InvalidWindow;
		SetResponseError(resp, "Target window was destroyed.");
		SessionState::PopulateWireStatus(resp.state);
		return false;
	}

	return true;
}

void HandleRequest(const MaaProtoPipe::RequestPacket& req, MaaProtoPipe::ResponsePacket& resp) noexcept
{
	switch (req.cmd)
	{
	case MaaProtoPipe::CmdType::Ping:
	{
		resp.status = MaaProtoPipe::StatusCode::Ok;
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::ActivateSession:
	{
		HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(req.hwnd));
		ActivateSession(hwnd, req.config, resp);
		break;
	}

	case MaaProtoPipe::CmdType::DeactivateSession:
	{
		DeactivateSession();
		resp.status = MaaProtoPipe::StatusCode::Ok;
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::UpdateConfig:
	{
		UpdateSessionConfig(req.config, resp);
		break;
	}

	case MaaProtoPipe::CmdType::GetStatus:
	{
		resp.status = MaaProtoPipe::StatusCode::Ok;
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::MoveCursor:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (!InputSynthesizer::MoveCursor(req.arg0, req.arg1))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "MoveCursor failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::TouchDown:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (req.arg0 < 0 || req.arg0 > 4)
		{
			resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
			SetResponseError(resp, "TouchDown contact out of range (0..4).");
		}
		else if (!InputSynthesizer::TouchDown(req.arg0, req.arg1, req.arg2, req.arg3))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "TouchDown failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::TouchMove:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (req.arg0 < 0 || req.arg0 > 4)
		{
			resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
			SetResponseError(resp, "TouchMove contact out of range (0..4).");
		}
		else if (!InputSynthesizer::TouchMove(req.arg0, req.arg1, req.arg2, req.arg3))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "TouchMove failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::TouchUp:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (req.arg0 < 0 || req.arg0 > 4)
		{
			resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
			SetResponseError(resp, "TouchUp contact out of range (0..4).");
		}
		else if (!InputSynthesizer::TouchUp(req.arg0))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "TouchUp failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::Scroll:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (!InputSynthesizer::Scroll(req.arg0, req.arg1))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "Scroll failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::RelativeMove:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (!InputSynthesizer::RelativeMove(req.arg0, req.arg1))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "RelativeMove failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::KeyDown:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (req.arg0 <= 0 || req.arg0 >= 256)
		{
			resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
			SetResponseError(resp, "KeyDown virtual key code out of range (1..255).");
		}
		else if (!InputSynthesizer::KeyDown(req.arg0))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "KeyDown failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::KeyUp:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (req.arg0 <= 0 || req.arg0 >= 256)
		{
			resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
			SetResponseError(resp, "KeyUp virtual key code out of range (1..255).");
		}
		else if (!InputSynthesizer::KeyUp(req.arg0))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "KeyUp failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	case MaaProtoPipe::CmdType::InputText:
	{
		if (!ValidateActiveTargetWindow(resp))
			return;
		if (req.text_len > MaaProtoPipe::kMaxTextUtf8Bytes)
		{
			resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
			SetResponseError(resp, "InputText length exceeds protocol limit.");
		}
		else if (!InputSynthesizer::InputText(req.text_utf8, req.text_len))
		{
			resp.status = MaaProtoPipe::StatusCode::InternalError;
			SetResponseError(resp, "InputText failed.");
		}
		else
		{
			resp.status = MaaProtoPipe::StatusCode::Ok;
		}
		SessionState::PopulateWireStatus(resp.state);
		break;
	}

	default:
	{
		resp.status = MaaProtoPipe::StatusCode::InvalidArgument;
		SetResponseError(resp, "Unknown command type.");
		SessionState::PopulateWireStatus(resp.state);
		break;
	}
	}
}
} // namespace

void RunPipeServerLoop()
{
	const std::wstring pipeName = MaaProtoPipe::BuildPipeName(GetCurrentProcessId());
	constexpr DWORD kBufSize = static_cast<DWORD>(sizeof(MaaProtoPipe::RequestPacket) + 256);

	HANDLE hPipe = INVALID_HANDLE_VALUE;
	while (hPipe == INVALID_HANDLE_VALUE)
	{
		hPipe = CreateNamedPipeW(
			pipeName.c_str(),
			PIPE_ACCESS_DUPLEX,
			PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
			1,
			kBufSize,
			kBufSize,
			0,
			nullptr);

		if (hPipe == INVALID_HANDLE_VALUE)
		{
			Sleep(200);
		}
	}

	while (true)
	{
		const BOOL connected = ConnectNamedPipe(hPipe, nullptr);
		if (!connected)
		{
			const DWORD err = GetLastError();
			if (err != ERROR_PIPE_CONNECTED)
			{
				Sleep(50);
				continue;
			}
		}

		while (true)
		{
			MaaProtoPipe::RequestPacket req{};
			DWORD bytesRead = 0;
			const BOOL readOk = ReadFile(hPipe, &req, sizeof(req), &bytesRead, nullptr);
			if (!readOk || bytesRead == 0)
			{
				// Client closed cleanly (ERROR_BROKEN_PIPE) or crashed unexpectedly
				break;
			}

			MaaProtoPipe::ResponsePacket resp{};
			resp.magic = MaaProtoPipe::kProtocolMagic;
			resp.version = MaaProtoPipe::kProtocolVersion;
			resp.seq = req.seq;

			if (bytesRead != sizeof(req) ||
				req.magic != MaaProtoPipe::kProtocolMagic ||
				req.version != MaaProtoPipe::kProtocolVersion)
			{
				resp.status = MaaProtoPipe::StatusCode::InvalidMagicOrVersion;
				SetResponseError(resp, "Invalid protocol magic, version, or packet size.");
				SessionState::PopulateWireStatus(resp.state);
			}
			else
			{
				HandleRequest(req, resp);
			}

			DWORD bytesWritten = 0;
			const BOOL writeOk = WriteFile(hPipe, &resp, sizeof(resp), &bytesWritten, nullptr);
			if (!writeOk || bytesWritten != sizeof(resp))
			{
				break;
			}
		}

		// Automatic recovery on client disconnect or crash: always restore the target window!
		if (SessionState::IsActive())
		{
			DeactivateSession();
		}

		FlushFileBuffers(hPipe);
		DisconnectNamedPipe(hPipe);
	}
}

} // namespace Proto
