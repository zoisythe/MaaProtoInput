#pragma once

#include <windows.h>

namespace Proto
{

class FocusMessageLoop
{
public:
	static void StartMessageLoop(int intervalMs) noexcept;
	static void PauseMessageLoop() noexcept;
	static void Shutdown() noexcept;
};

} // namespace Proto
