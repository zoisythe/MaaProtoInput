#pragma once

#include <cstdint>
#include <string>

namespace MaaProtoPipe
{

inline constexpr uint32_t kProtocolMagic = 0x4D504931u; // "MPI1"
inline constexpr uint32_t kProtocolVersion = 1u;
inline constexpr size_t kMaxTextUtf8Bytes = 1024u;

inline std::wstring BuildPipeName(uint32_t pid)
{
    return LR"(\\.\pipe\MaaProtoInput_v1_)" + std::to_wstring(pid);
}

enum class CmdType : uint32_t
{
    Ping = 1,
    ActivateSession = 2,
    DeactivateSession = 3,
    UpdateConfig = 4,
    GetStatus = 5,
    MoveCursor = 10,
    TouchDown = 11,
    TouchMove = 12,
    TouchUp = 13,
    Scroll = 14,
    RelativeMove = 15,
    KeyDown = 16,
    KeyUp = 17,
    InputText = 18,
};

enum class StatusCode : uint32_t
{
    Ok = 0,
    InvalidMagicOrVersion = 1,
    InvalidWindow = 2,
    NotActive = 3,
    InvalidArgument = 4,
    InternalError = 5,
};

#pragma pack(push, 1)

struct WireConfig
{
    uint32_t flags;
    int32_t focus_loop_interval_ms;
    int32_t input_width;
    int32_t input_height;
};

struct WireStatus
{
    uint8_t session_active;
    uint8_t raw_input_mouse_subscribed;
    uint8_t raw_input_keyboard_subscribed;
    uint8_t reserved0;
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
};

struct RequestPacket
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    CmdType cmd;
    uint64_t hwnd;
    WireConfig config;
    int32_t arg0; // contact / vk_code / dx / x
    int32_t arg1; // x / dy / y
    int32_t arg2; // y / pressure
    int32_t arg3; // pressure
    uint32_t text_len;
    char text_utf8[kMaxTextUtf8Bytes];
};

struct ResponsePacket
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    StatusCode status;
    WireStatus state;
    char error_utf8[256];
};

#pragma pack(pop)

} // namespace MaaProtoPipe
