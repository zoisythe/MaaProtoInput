#pragma once
#include <windows.h>

namespace ProtoHost
{
int Run(HINSTANCE instance);
void Render(HWND host);
void Disconnect();
} // namespace ProtoHost
