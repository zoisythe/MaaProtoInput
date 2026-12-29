#pragma once

#include <memory>
#include <vector>

#include "Hook.h"

namespace Proto
{

class HookManager
{
private:
	std::vector<std::unique_ptr<Hook>> hooks{};

	static HookManager& Instance();

	HookManager();

public:
	static void InstallAllHooks();
	static void UninstallAllHooks();
};

} // namespace Proto
