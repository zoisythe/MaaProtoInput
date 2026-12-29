#pragma once

#include <Windows.h>
#include <cstdarg>
#include <cstdio>

inline void AtlCompatTraceV(const char* fmt, va_list ap) noexcept {
    char buf[1024]{};
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    OutputDebugStringA(buf);
}

inline void AtlCompatTrace(const char* fmt, ...) noexcept {
    va_list ap;
    va_start(ap, fmt);
    AtlCompatTraceV(fmt, ap);
    va_end(ap);
}

#define ATLTRACE(...) AtlCompatTrace(__VA_ARGS__)
#define ATLTRACE2(fmt, ap) AtlCompatTraceV((fmt), (ap))
