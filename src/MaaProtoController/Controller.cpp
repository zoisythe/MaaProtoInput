#include "Config/Config.h"
#include "Config/WindowTarget.h"

#include <MaaFramework/MaaAPI.h>
#include <MaaPlugin/MaaCustomControllerPlugin.h>
#include <meojson/json.hpp>

#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {
using Capture = std::shared_ptr<MaaController>;

Capture make_capture(MaaController* raw)
{
    return {raw, MaaControllerDestroy};
}

MaaWin32ScreencapMethod to_maa_screencap(maaproto::ScreencapMethod method) noexcept
{
    return method == maaproto::ScreencapMethod::PrintWindow
        ? MaaWin32ScreencapMethod_PrintWindow
        : MaaWin32ScreencapMethod_FramePool;
}

std::filesystem::path plugin_directory()
{
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&plugin_directory),
            &mod)
        || !mod) {
        return {};
    }
    std::vector<wchar_t> buf(1024, L'\0');
    while (true) {
        const DWORD len = GetModuleFileNameW(mod, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0)
            return {};
        if (len < buf.size() - 1)
            return std::filesystem::path(std::wstring_view(buf.data(), len)).parent_path();
        if (buf.size() >= 32768)
            return {};
        buf.resize(buf.size() * 2, L'\0');
    }
}

bool succeeded(MaaController* ctrl, MaaCtrlId id)
{
    return id != MaaInvalidId && MaaControllerWait(ctrl, id) == MaaStatus_Succeeded;
}

std::string proto_error(const char* fallback)
{
    const char* err = MaaProtoInput_GetLastError();
    return (err && *err) ? std::string(err) : std::string(fallback);
}

bool is_live_target(HWND hwnd, DWORD pid) noexcept
{
    DWORD current = 0;
    return hwnd != nullptr && GetWindowThreadProcessId(hwnd, &current) && current == pid;
}

struct Controller
{
    const maaproto::ControllerConfig config;
    // Lock hierarchy: capture_mutex -> session_mutex -> state_mutex (leaf lock, never held during waits or IPC).
    std::mutex capture_mutex;
    std::mutex session_mutex;
    mutable std::mutex state_mutex;
    Capture capture;
    HWND hwnd = nullptr;
    DWORD pid = 0;
    MaaProtoSessionHandle session = 0;
    std::string last_error;

    explicit Controller(maaproto::ControllerConfig c) : config(std::move(c)) {}

    ~Controller()
    {
        std::lock_guard cap_lock(capture_mutex);
        std::lock_guard sess_lock(session_mutex);
        detach_session_locked();
        std::lock_guard state_lock(state_mutex);
        capture.reset();
        hwnd = nullptr;
        pid = 0;
    }

    void set_error(std::string message)
    {
        std::lock_guard lock(state_mutex);
        last_error = std::move(message);
    }

    bool same_target_locked() const noexcept
    {
        return capture && is_live_target(hwnd, pid);
    }

    HWND resolve_target(std::string& error_out) const
    {
        return maaproto::resolve_target_window(config.target, error_out);
    }

    HWND current_or_resolved_target() const
    {
        {
            std::lock_guard lock(state_mutex);
            if (hwnd)
                return hwnd;
        }
        std::string ignored;
        return resolve_target(ignored);
    }

    bool detach_session_locked()
    {
        MaaProtoSessionHandle handle = 0;
        {
            std::lock_guard lock(state_mutex);
            handle = std::exchange(session, 0);
        }
        return !handle || MaaProtoInput_Detach(handle);
    }

    MaaProtoSessionHandle resume_session_locked()
    {
        HWND target = nullptr;
        DWORD target_pid = 0;
        {
            std::lock_guard lock(state_mutex);
            if (!same_target_locked()) {
                last_error = "Controller is not connected to a live target window";
                return 0;
            }
            if (session)
                return session;
            target = hwnd;
            target_pid = pid;
        }

        auto handle = MaaProtoInput_AttachWindow(target, nullptr, &config.input);
        if (!handle) {
            auto err = proto_error("MaaProtoInput_AttachWindow failed");
            std::lock_guard lock(state_mutex);
            capture.reset();
            last_error = std::move(err);
            return 0;
        }

        bool valid = false;
        {
            std::lock_guard lock(state_mutex);
            if (capture && hwnd == target && pid == target_pid && is_live_target(target, target_pid)) {
                session = handle;
                last_error.clear();
                valid = true;
            }
        }
        if (!valid) {
            MaaProtoInput_Detach(handle);
            set_error("Target window changed or closed while resuming input session");
            return 0;
        }
        return handle;
    }

    MaaProtoSessionHandle resume_session()
    {
        {
            std::lock_guard lock(state_mutex);
            if (!same_target_locked()) {
                last_error = "Controller is not connected to a live target window";
                return 0;
            }
            if (session)
                return session;
        }
        std::lock_guard sess_lock(session_mutex);
        return resume_session_locked();
    }

    bool connected() const
    {
        Capture cap;
        HWND target = nullptr;
        DWORD target_pid = 0;
        MaaProtoSessionHandle s = 0;
        {
            std::lock_guard lock(state_mutex);
            cap = capture;
            target = hwnd;
            target_pid = pid;
            s = session;
        }
        if (!cap || !is_live_target(target, target_pid))
            return false;
        // Inactive may release input while the Tasker still needs a connected controller.
        return MaaControllerConnected(cap.get()) && (!s || MaaProtoInput_IsConnected(s));
    }

    bool connect()
    {
        std::lock_guard cap_lock(capture_mutex);
        std::lock_guard sess_lock(session_mutex);

        Capture existing_cap;
        MaaProtoSessionHandle existing_session = 0;
        {
            std::lock_guard lock(state_mutex);
            if (same_target_locked()) {
                existing_cap = capture;
                existing_session = session;
            }
        }
        if (existing_cap && MaaControllerConnected(existing_cap.get())) {
            if (existing_session && MaaProtoInput_IsConnected(existing_session)) {
                set_error({});
                return true;
            }
            if (!existing_session) {
                // Re-attach input on demand without recreating the active capture session.
                return resume_session_locked() != 0;
            }
        }

        detach_session_locked();
        {
            std::lock_guard lock(state_mutex);
            capture.reset();
            hwnd = nullptr;
            pid = 0;
        }

        std::string target_err;
        HWND target = resolve_target(target_err);
        DWORD process = 0;
        if (!target || !GetWindowThreadProcessId(target, &process)) {
            set_error(target_err.empty() ? "Target window not found or invalid" : std::move(target_err));
            return false;
        }

        // Attach input first so background-paused windows receive FakeFocus and render frames before capture probes them.
        auto handle = MaaProtoInput_AttachWindow(target, nullptr, &config.input);
        if (!handle) {
            set_error(proto_error("MaaProtoInput_AttachWindow failed"));
            return false;
        }

        Capture next = make_capture(MaaWin32ControllerCreate(
            target, to_maa_screencap(config.screencap_method), MaaWin32InputMethod_None, MaaWin32InputMethod_None));
        bool raw = true;
        if (!next || !MaaControllerSetOption(next.get(), MaaCtrlOption_ScreenshotUseRawSize, &raw, sizeof(raw))
            || !succeeded(next.get(), MaaControllerPostConnection(next.get()))) {
            MaaProtoInput_Detach(handle);
            set_error(std::format("Capture connection failed ({})", maaproto::screencap_method_name(config.screencap_method)));
            return false;
        }

        {
            std::lock_guard lock(state_mutex);
            hwnd = target;
            pid = process;
            capture = std::move(next);
            session = handle;
            last_error.clear();
        }
        return true;
    }

    bool inactive()
    {
        std::lock_guard cap_lock(capture_mutex);
        std::lock_guard sess_lock(session_mutex);

        Capture cap;
        {
            std::lock_guard lock(state_mutex);
            cap = capture;
        }
        if (!cap)
            return true;

        bool ok = succeeded(cap.get(), MaaControllerPostInactive(cap.get()));
        if (!ok)
            set_error("Capture inactive failed");

        if (config.detach_on_inactive && !detach_session_locked()) {
            auto err = proto_error("MaaProtoInput_Detach failed");
            std::lock_guard lock(state_mutex);
            capture.reset();
            last_error = std::move(err);
            return false;
        }
        return ok;
    }

    bool screencap(MaaImageBuffer* out)
    {
        if (!out)
            return false;

        std::lock_guard cap_lock(capture_mutex);
        if (!resume_session())
            return false;

        Capture cap;
        {
            std::lock_guard lock(state_mutex);
            cap = capture;
        }
        if (!cap)
            return false;

        if (!succeeded(cap.get(), MaaControllerPostScreencap(cap.get())) || !MaaControllerCachedImage(cap.get(), out)) {
            set_error(std::format("Capture screencap failed ({})", maaproto::screencap_method_name(config.screencap_method)));
            return false;
        }
        return true;
    }

    bool info(MaaStringBuffer* out) const
    {
        if (!out)
            return false;

        Capture cap;
        HWND target = nullptr;
        DWORD target_pid = 0;
        MaaProtoSessionHandle s = 0;
        std::string err;
        {
            std::lock_guard lock(state_mutex);
            cap = capture;
            target = hwnd;
            target_pid = pid;
            s = session;
            err = last_error;
        }

        const bool live = cap && is_live_target(target, target_pid);
        bool is_connected = live && MaaControllerConnected(cap.get());

        json::object obj;
        obj["backend"] = "MaaProtoInput";
        obj["screencap_method"] = maaproto::screencap_method_name(config.screencap_method);
        obj["flags"] = maaproto::format_flags_hex(config.input.flags);
        obj["detach_on_inactive"] = config.detach_on_inactive;
        if (!config.config_path.empty())
            obj["config_path"] = config.config_path;
        obj["attached"] = (s != 0);
        if (target) {
            obj["hwnd"] = std::format("0x{:X}", reinterpret_cast<uintptr_t>(target));
            obj["pid"] = static_cast<uint64_t>(target_pid);
        }

        if (s != 0) {
            MaaProtoStatus status {sizeof(status)};
            if (MaaProtoInput_GetStatus(s, &status)) {
                obj["client_width"] = status.client_width;
                obj["client_height"] = status.client_height;
                obj["physical_width"] = status.physical_width;
                obj["physical_height"] = status.physical_height;
                obj["virtual_mouse_x"] = status.virtual_mouse_x;
                obj["virtual_mouse_y"] = status.virtual_mouse_y;
                obj["raw_input_mouse_subscribed"] = (status.raw_input_mouse_subscribed != 0);
                obj["raw_input_keyboard_subscribed"] = (status.raw_input_keyboard_subscribed != 0);
                obj["active_flags"] = maaproto::format_flags_hex(status.active_flags);
                obj["events"] = status.synthesized_events_count;
                is_connected = is_connected && (status.session_active != 0);
            }
            else {
                is_connected = false;
                if (err.empty())
                    err = proto_error("MaaProtoInput_GetStatus failed");
            }
        }

        obj["connected"] = is_connected;
        if (!err.empty())
            obj["last_error"] = err;

        return MaaStringBufferSet(out, obj.to_string().c_str());
    }
};

template<typename F>
MaaBool guarded(void* arg, F fn) noexcept
{
    if (!arg)
        return false;
    try {
        return std::invoke(fn, *static_cast<Controller*>(arg));
    }
    catch (...) {
        return false;
    }
}

template<typename F, typename... Args>
MaaBool input(void* arg, F fn, Args... args) noexcept
{
    return guarded(arg, [&](Controller& c) {
        auto s = c.resume_session();
        if (!s)
            return false;
        if (!fn(s, args...)) {
            c.set_error(proto_error("MaaProtoInput call failed"));
            return false;
        }
        return true;
    });
}

MaaBool app(const char* intent, void*) { return !intent || !*intent; }

const MaaCustomControllerCallbacks callbacks {
    .connect = [](void* a) { return guarded(a, &Controller::connect); },
    .connected = [](void* a) { return guarded(a, &Controller::connected); },
    .request_uuid = [](void* a, MaaStringBuffer* out) {
        return guarded(a, [&](Controller& c) {
            // MaaFramework also asks for a UUID before executing the connection job.
            HWND target = c.current_or_resolved_target();
            return out && target && MaaStringBufferSet(out, std::format("MaaProtoInput:0x{:X}", uintptr_t(target)).c_str());
        });
    },
    .get_features = [](void*) -> MaaControllerFeature {
        return MaaControllerFeature_UseMouseDownAndUpInsteadOfClick | MaaControllerFeature_UseKeyboardDownAndUpInsteadOfClick;
    },
    .start_app = app,
    .stop_app = app,
    .screencap = [](void* a, MaaImageBuffer* out) { return guarded(a, [&](Controller& c) { return c.screencap(out); }); },
    .click = [](int x, int y, void* a) { return input(a, MaaProtoInput_Click, x, y, MaaProtoMouseButton_Left, 0); },
    .swipe = [](int x, int y, int x2, int y2, int ms, void* a) {
        return input(a, MaaProtoInput_Swipe, x, y, x2, y2, ms, MaaProtoMouseButton_Left);
    },
    .touch_down = [](int c, int x, int y, int p, void* a) { return input(a, MaaProtoInput_TouchDown, c, x, y, p); },
    .touch_move = [](int c, int x, int y, int p, void* a) { return input(a, MaaProtoInput_TouchMove, c, x, y, p); },
    .touch_up = [](int c, void* a) { return input(a, MaaProtoInput_TouchUp, c); },
    .click_key = [](int key, void* a) { return input(a, MaaProtoInput_ClickKey, key, 0); },
    .input_text = [](const char* text, void* a) -> MaaBool { return text && input(a, MaaProtoInput_InputText, text); },
    .key_down = [](int key, void* a) { return input(a, MaaProtoInput_KeyDown, key); },
    .key_up = [](int key, void* a) { return input(a, MaaProtoInput_KeyUp, key); },
    .scroll = [](int x, int y, void* a) { return input(a, MaaProtoInput_Scroll, x, y); },
    .relative_move = [](int x, int y, void* a) { return input(a, MaaProtoInput_RelativeMove, x, y); },
    .shell = nullptr,
    .inactive = [](void* a) { return guarded(a, &Controller::inactive); },
    .get_info = [](void* a, MaaStringBuffer* out) { return guarded(a, [&](Controller& c) { return c.info(out); }); },
};
} // namespace

extern "C" MAA_PLUGIN_API uint32_t GetApiVersion()
{
    return MAA_CUSTOM_CONTROLLER_PLUGIN_API_VERSION;
}

extern "C" MAA_PLUGIN_API MaaBool CreateCustomController(const char* json, MaaCustomControllerPluginInstance* instance)
try {
    if (!json || !instance || instance->callbacks || instance->callbacks_size || instance->controller_arg
        || MaaProtoInput_GetAbiVersion() != MAAPROTO_INPUT_ABI_VERSION)
        return false;
    auto cfg = maaproto::parse_config_json(json, plugin_directory(), true);
    *instance = {&callbacks, sizeof(callbacks), new Controller(std::move(cfg))};
    return true;
}
catch (...) {
    return false;
}

extern "C" MAA_PLUGIN_API void ReleaseCustomController(void* arg)
{
    delete static_cast<Controller*>(arg);
}
