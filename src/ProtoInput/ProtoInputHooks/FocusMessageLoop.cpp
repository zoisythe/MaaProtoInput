#include "FocusMessageLoop.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

#include "InstallHooks.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
std::mutex g_loopMutex{};
std::condition_variable g_loopCv{};
HANDLE g_loopThread = nullptr;
bool g_loopRunning = false;
bool g_loopShutdown = false;
int g_intervalMs = 50;

DWORD WINAPI FocusLoopThreadProc(LPVOID)
{
	AddThreadToACL(GetCurrentThreadId());

	std::unique_lock<std::mutex> lock(g_loopMutex);
	while (!g_loopShutdown)
	{
		if (!g_loopRunning)
		{
			g_loopCv.wait(lock, []() { return g_loopRunning || g_loopShutdown; });
			continue;
		}

		const int waitMs = std::max(5, g_intervalMs);
		lock.unlock();

		if (SessionState::IsActive())
		{
			HWND hwnd = SessionState::GetTargetHwnd();
			if (hwnd != nullptr && IsWindow(hwnd))
			{
				// As on initial attach, avoid WM_ACTIVATE: DefWindowProc may activate the real window.
				PostMessageW(hwnd, WM_ACTIVATEAPP, TRUE, 0);
				PostMessageW(hwnd, WM_NCACTIVATE, TRUE, 0);
				PostMessageW(hwnd, WM_SETFOCUS, 0, 0);
			}
		}

		lock.lock();
		g_loopCv.wait_for(lock, std::chrono::milliseconds(waitMs), []() {
			return !g_loopRunning || g_loopShutdown;
		});
	}

	return 0;
}
} // namespace

void FocusMessageLoop::StartMessageLoop(int intervalMs) noexcept
{
	std::lock_guard<std::mutex> lock(g_loopMutex);
	g_intervalMs = (intervalMs > 0) ? intervalMs : 50;
	g_loopRunning = true;
	g_loopShutdown = false;

	if (g_loopThread == nullptr)
	{
		g_loopThread = CreateThread(nullptr, 0, FocusLoopThreadProc, nullptr, 0, nullptr);
	}
	g_loopCv.notify_all();
}

void FocusMessageLoop::PauseMessageLoop() noexcept
{
	std::lock_guard<std::mutex> lock(g_loopMutex);
	g_loopRunning = false;
	g_loopCv.notify_all();
}

void FocusMessageLoop::Shutdown() noexcept
{
	HANDLE threadToWait = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_loopMutex);
		g_loopRunning = false;
		g_loopShutdown = true;
		threadToWait = g_loopThread;
		g_loopThread = nullptr;
		g_loopCv.notify_all();
	}

	if (threadToWait != nullptr)
	{
		WaitForSingleObject(threadToWait, 1000);
		CloseHandle(threadToWait);
	}
}

} // namespace Proto
