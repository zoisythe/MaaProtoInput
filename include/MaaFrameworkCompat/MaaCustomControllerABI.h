#pragma once

/**
 * Standalone binary-compatible C ABI definitions matching MaaFramework >= 6.1.0-rc
 * (<MaaFramework/MaaDef.h>, <MaaFramework/Instance/MaaCustomController.h>,
 *  <MaaPlugin/MaaCustomControllerPlugin.h>, and <MaaFramework/Utility/MaaBuffer.h>).
 */

#include <stdint.h>

#if defined(_WIN32)
    #define MAA_COMPAT_CALL __cdecl
    #if defined(MAA_PLUGIN_EXPORTS)
        #define MAA_PLUGIN_API __declspec(dllexport)
    #else
        #define MAA_PLUGIN_API __declspec(dllimport)
    #endif
#else
    #define MAA_COMPAT_CALL
    #define MAA_PLUGIN_API __attribute__((visibility("default")))
#endif

#define MAA_CUSTOM_CONTROLLER_ABI_VERSION 1u
#define MAA_CUSTOM_CONTROLLER_PLUGIN_API_VERSION 1u

#ifdef __cplusplus
extern "C"
{
#endif

    typedef uint8_t MaaBool;
    typedef uint64_t MaaSize;
    typedef int64_t MaaId;
    typedef MaaId MaaCtrlId;
    typedef int32_t MaaStatus;
    typedef int32_t MaaOption;
    typedef MaaOption MaaCtrlOption;
    typedef void* MaaOptionValue;
    typedef uint64_t MaaOptionValueSize;
    typedef uint64_t MaaWin32ScreencapMethod;
    typedef uint64_t MaaWin32InputMethod;

    enum
    {
        MaaStatus_Invalid = 0,
        MaaStatus_Pending = 1000,
        MaaStatus_Running = 2000,
        MaaStatus_Succeeded = 3000,
        MaaStatus_Failed = 4000,
        MaaStatus_Cancelled = 6000,
    };

    enum
    {
        MaaCtrlOption_ScreenshotUseRawSize = 3,
    };

    #define MaaWin32ScreencapMethod_None 0ULL
    #define MaaWin32ScreencapMethod_GDI 1ULL
    #define MaaWin32ScreencapMethod_FramePool (1ULL << 1)
    #define MaaWin32ScreencapMethod_DXGI_DesktopDup (1ULL << 2)
    #define MaaWin32ScreencapMethod_DXGI_DesktopDup_Window (1ULL << 3)
    #define MaaWin32ScreencapMethod_PrintWindow (1ULL << 4)
    #define MaaWin32ScreencapMethod_ScreenDC (1ULL << 5)
    #define MaaWin32ScreencapMethod_Background (MaaWin32ScreencapMethod_FramePool | MaaWin32ScreencapMethod_PrintWindow)

    #define MaaWin32InputMethod_None 0ULL
    #define MaaWin32InputMethod_PostMessage (1ULL << 2)

    typedef struct MaaStringBuffer MaaStringBuffer;
    typedef struct MaaImageBuffer MaaImageBuffer;
    typedef struct MaaController MaaController;

    typedef uint64_t MaaControllerFeature;
    #define MaaControllerFeature_None 0ULL
    #define MaaControllerFeature_UseMouseDownAndUpInsteadOfClick 1ULL
    #define MaaControllerFeature_UseKeyboardDownAndUpInsteadOfClick (1ULL << 1)
    #define MaaControllerFeature_NoScalingTouchPoints (1ULL << 2)

    typedef struct MaaCustomControllerCallbacks
    {
        MaaBool (*connect)(void* trans_arg);
        MaaBool (*connected)(void* trans_arg);
        MaaBool (*request_uuid)(void* trans_arg, /* out */ MaaStringBuffer* buffer);
        MaaControllerFeature (*get_features)(void* trans_arg);
        MaaBool (*start_app)(const char* intent, void* trans_arg);
        MaaBool (*stop_app)(const char* intent, void* trans_arg);
        MaaBool (*screencap)(void* trans_arg, /* out */ MaaImageBuffer* buffer);
        MaaBool (*click)(int32_t x, int32_t y, void* trans_arg);
        MaaBool (*swipe)(int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t duration, void* trans_arg);
        MaaBool (*touch_down)(int32_t contact, int32_t x, int32_t y, int32_t pressure, void* trans_arg);
        MaaBool (*touch_move)(int32_t contact, int32_t x, int32_t y, int32_t pressure, void* trans_arg);
        MaaBool (*touch_up)(int32_t contact, void* trans_arg);
        MaaBool (*click_key)(int32_t keycode, void* trans_arg);
        MaaBool (*input_text)(const char* text, void* trans_arg);
        MaaBool (*key_down)(int32_t keycode, void* trans_arg);
        MaaBool (*key_up)(int32_t keycode, void* trans_arg);
        MaaBool (*scroll)(int32_t dx, int32_t dy, void* trans_arg);
        MaaBool (*relative_move)(int32_t dx, int32_t dy, void* trans_arg);
        MaaBool (*shell)(const char* cmd, int64_t timeout, void* trans_arg, /* out */ MaaStringBuffer* buffer);
        MaaBool (*inactive)(void* trans_arg);
        MaaBool (*get_info)(void* trans_arg, /* out */ MaaStringBuffer* buffer);
    } MaaCustomControllerCallbacks;

    typedef struct MaaCustomControllerPluginInstance
    {
        const MaaCustomControllerCallbacks* callbacks;
        MaaSize callbacks_size;
        void* controller_arg;
    } MaaCustomControllerPluginInstance;

#ifdef __cplusplus
}
#endif
