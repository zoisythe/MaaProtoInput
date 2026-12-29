#pragma once

#include <stdint.h>
#include <wchar.h>

#if defined(_WIN32)
    #if defined(PROTOINPUTLOADER_EXPORTS)
        #define MAAPROTO_API __declspec(dllexport)
    #else
        #define MAAPROTO_API __declspec(dllimport)
    #endif
    #define MAAPROTO_CALL __cdecl
#else
    #define MAAPROTO_API
    #define MAAPROTO_CALL
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    /** Compare for equality before passing any structures or opening a session.
     * Bump on incompatible public ABI changes. Independent of the pipe protocol. */
    #define MAAPROTO_INPUT_ABI_VERSION 1u
    MAAPROTO_API uint32_t MAAPROTO_CALL MaaProtoInput_GetAbiVersion(void);

    /** 0 indicates an invalid session handle. */
    typedef uint32_t MaaProtoSessionHandle;

    /** Mouse button / contact IDs. */
    enum MaaProtoMouseButton
    {
        MaaProtoMouseButton_Left = 0,
        MaaProtoMouseButton_Right = 1,
        MaaProtoMouseButton_Middle = 2,
        MaaProtoMouseButton_X1 = 3,
        MaaProtoMouseButton_X2 = 4,
    };

    /** Bitmask flags controlling background input isolation and synthesis behavior. */
    enum MaaProtoFeatureFlags
    {
        MaaProtoFlag_None = 0u,

        /** Synthesize RawInput packets (WM_INPUT + GetRawInputData / GetRawInputBuffer). */
        MaaProtoFlag_SendRawInput = (1u << 0),

        /** Synthesize signed Win32 window messages (WM_MOUSEMOVE, WM_*BUTTON*, WM_KEY*, WM_CHAR, WM_MOUSE*WHEEL). */
        MaaProtoFlag_SendWindowMessages = (1u << 1),

        /** Also translate mouse actions into WM_POINTER* touch messages. */
        MaaProtoFlag_SendPointerMessages = (1u << 2),

        /** Route mouse and character messages to the deepest child window under the virtual cursor. */
        MaaProtoFlag_MessageSubWindows = (1u << 3),

        /** Maintain background active/focus state via Focus API hooks and WndProc focus shield. */
        MaaProtoFlag_FakeFocus = (1u << 4),

        /** Optional fallback: periodically post activation messages to the message queue. */
        MaaProtoFlag_FocusMessageLoop = (1u << 5),

        /** Keep the real desktop mouse cursor visible as IDC_ARROW when passing over the target window. */
        MaaProtoFlag_ProtectDesktopCursor = (1u << 6),

        /** Filter out unsigned physical mouse/keyboard/character queue messages while attached. */
        MaaProtoFlag_BlockExternalInput = (1u << 7),

        /** Virtualize ClipCursor / GetClipCursor inside client bounds so the desktop cursor is never trapped. */
        MaaProtoFlag_FakeClipCursor = (1u << 8),

        /** Automatically convert physical client coordinates to target-process logical client coordinates on DPI mismatch. */
        MaaProtoFlag_AutoDpiScale = (1u << 9),

        /** Suppress window activation (MA_NOACTIVATEANDEAT) when clicking the client area with the desktop mouse. */
        MaaProtoFlag_BlockClientMouseActivate = (1u << 10),

        /** Recommended default flag set for background window control. */
        MaaProtoFlag_Default = (MaaProtoFlag_SendRawInput | MaaProtoFlag_SendWindowMessages | MaaProtoFlag_FakeFocus
                                | MaaProtoFlag_ProtectDesktopCursor | MaaProtoFlag_BlockExternalInput | MaaProtoFlag_FakeClipCursor
                                | MaaProtoFlag_AutoDpiScale),
    };

    typedef struct MaaProtoConfig
    {
        uint32_t struct_size;
        uint32_t flags;
        /** Interval in milliseconds when MaaProtoFlag_FocusMessageLoop is enabled (default: 50). */
        int32_t focus_loop_interval_ms;
        /**
         * Optional source coordinate resolution (0 = use target window physical client resolution).
         * When > 0, input (x, y) coordinates are mapped linearly from [0..input_width) x [0..input_height)
         * onto the target window's logical client rectangle.
         */
        int32_t input_width;
        int32_t input_height;
    } MaaProtoConfig;

    typedef struct MaaProtoStatus
    {
        uint32_t struct_size;
        uint8_t connected;
        uint8_t session_active;
        uint8_t raw_input_mouse_subscribed;
        uint8_t raw_input_keyboard_subscribed;
        uint32_t target_pid;
        uint64_t target_hwnd;
        int32_t client_width;
        int32_t client_height;
        int32_t physical_width;
        int32_t physical_height;
        int32_t virtual_mouse_x;
        int32_t virtual_mouse_y;
        uint32_t pressed_mouse_buttons_mask;
        uint32_t active_flags;
        uint64_t synthesized_events_count;
    } MaaProtoStatus;

    /** Populate out_config with recommended defaults. */
    MAAPROTO_API void MAAPROTO_CALL MaaProtoInput_GetDefaultConfig(MaaProtoConfig* out_config);

    /**
     * Attach to an existing target window handle and activate background input isolation.
     *
     * @param hwnd        Target window handle (HWND cast to void*).
     * @param runtime_dir Optional folder containing runtime helper binaries; NULL or empty uses the loader DLL directory.
     * @param config      Optional session configuration; NULL uses MaaProtoInput_GetDefaultConfig().
     * @return Non-zero session handle on success, or 0 on failure (call MaaProtoInput_GetLastError() for details).
     */
    MAAPROTO_API MaaProtoSessionHandle MAAPROTO_CALL
        MaaProtoInput_AttachWindow(void* hwnd, const wchar_t* runtime_dir, const MaaProtoConfig* config);

    /**
     * Cleanly detach from the target window, releasing held virtual inputs, restoring native RawInput
     * subscriptions, unsubclassing WndProc, and restoring cursor state so the user can resume manual control.
     */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_Detach(MaaProtoSessionHandle session);

    /** Check whether the session IPC channel and target window are still alive and active. */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_IsConnected(MaaProtoSessionHandle session);

    /** Dynamically update configuration flags on an active session. */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_UpdateConfig(MaaProtoSessionHandle session, const MaaProtoConfig* config);

    /** Query live telemetry and geometry state from the target window session. */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_GetStatus(MaaProtoSessionHandle session, MaaProtoStatus* out_status);

    /** Move virtual cursor to client coordinates (x, y) without changing button state. */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_MoveCursor(MaaProtoSessionHandle session, int32_t x, int32_t y);

    /** Press mouse button (contact 0..4) at client coordinates (x, y). */
    MAAPROTO_API uint8_t MAAPROTO_CALL
        MaaProtoInput_TouchDown(MaaProtoSessionHandle session, int32_t contact, int32_t x, int32_t y, int32_t pressure);

    /** Drag/move virtual cursor to client coordinates (x, y) for contact (0..4). */
    MAAPROTO_API uint8_t MAAPROTO_CALL
        MaaProtoInput_TouchMove(MaaProtoSessionHandle session, int32_t contact, int32_t x, int32_t y, int32_t pressure);

    /** Release mouse button (contact 0..4) at the current virtual cursor position. */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_TouchUp(MaaProtoSessionHandle session, int32_t contact);

    /** Convenience synchronous click at (x, y) with configurable hold duration in milliseconds (default if <= 0: 25ms). */
    MAAPROTO_API uint8_t MAAPROTO_CALL
        MaaProtoInput_Click(MaaProtoSessionHandle session, int32_t x, int32_t y, int32_t contact, int32_t hold_ms);

    /** Convenience synchronous interpolated swipe from (x1, y1) to (x2, y2) over duration_ms. */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_Swipe(
        MaaProtoSessionHandle session,
        int32_t x1,
        int32_t y1,
        int32_t x2,
        int32_t y2,
        int32_t duration_ms,
        int32_t contact);

    /**
     * Scroll mouse wheel at the current virtual cursor position.
     * dy: vertical wheel delta (e.g. +120 = up, -120 = down); dx: horizontal wheel delta (+120 = right, -120 = left).
     */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_Scroll(MaaProtoSessionHandle session, int32_t dx, int32_t dy);

    /**
     * Inject relative mouse displacement (dx, dy) directly (RAWMOUSE relative delta + virtual cursor offset),
     * designed for 3D camera rotation where the target application re-centers the cursor each frame.
     */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_RelativeMove(MaaProtoSessionHandle session, int32_t dx, int32_t dy);

    /** Press virtual key (Win32 VK_* code). */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_KeyDown(MaaProtoSessionHandle session, int32_t vk_code);

    /** Release virtual key (Win32 VK_* code). */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_KeyUp(MaaProtoSessionHandle session, int32_t vk_code);

    /** Press and release virtual key with configurable hold duration in milliseconds (default if <= 0: 25ms). */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_ClickKey(MaaProtoSessionHandle session, int32_t vk_code, int32_t hold_ms);

    /** Inject arbitrary UTF-8 text string as signed UTF-16 character messages (WM_CHAR). */
    MAAPROTO_API uint8_t MAAPROTO_CALL MaaProtoInput_InputText(MaaProtoSessionHandle session, const char* utf8_text);

    /** Retrieve thread-local UTF-8 error message from the last failed call on the current thread. */
    MAAPROTO_API const char* MAAPROTO_CALL MaaProtoInput_GetLastError(void);

#ifdef __cplusplus
}
#endif
