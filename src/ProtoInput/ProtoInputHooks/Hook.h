#pragma once

namespace Proto
{

class Hook
{
private:
	bool isInstalled = false;

	virtual void InstallImpl() = 0;
	virtual void UninstallImpl() = 0;

public:
	virtual ~Hook() = default;
	virtual const char* GetHookName() const = 0;

	void Install()
	{
		if (isInstalled)
			return;
		InstallImpl();
		isInstalled = true;
	}

	void Uninstall()
	{
		if (!isInstalled)
			return;
		UninstallImpl();
		isInstalled = false;
	}

	bool IsInstalled() const
	{
		return isInstalled;
	}
};

} // namespace Proto
