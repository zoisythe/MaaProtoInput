#include "Config.h"
#include <MaaFramework/MaaAPI.h>
#include <MaaPlugin/MaaCustomControllerPlugin.h>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

namespace {
using Capture = std::unique_ptr<MaaController, decltype(&MaaControllerDestroy)>;

bool succeeded(MaaController* ctrl, MaaCtrlId id)
{
    return id != MaaInvalidId && MaaControllerWait(ctrl, id) == MaaStatus_Succeeded;
}

struct Controller
{
    const ControllerConfig config;
    std::mutex mutex;
    Capture capture {nullptr, MaaControllerDestroy};
    HWND hwnd = nullptr;
    DWORD pid = 0;
    MaaProtoSessionHandle session = 0;

    explicit Controller(ControllerConfig c) : config(std::move(c)) {}
    ~Controller() { detach(); }

    bool detach()
    {
        auto handle = std::exchange(session, 0);
        return !handle || MaaProtoInput_Detach(handle);
    }

    bool same_target() const
    {
        DWORD current = 0;
        return capture && GetWindowThreadProcessId(hwnd, &current) && current == pid;
    }

    bool connected() const
    {
        // Inactive may release input while the Tasker still needs a connected controller.
        return same_target() && MaaControllerConnected(capture.get()) && (!session || MaaProtoInput_IsConnected(session));
    }

    HWND resolve_target() const
    {
        if (config.hwnd)
            return config.hwnd;
        return FindWindowW(config.class_name.empty() ? nullptr : config.class_name.c_str(),
                           config.title.empty() ? nullptr : config.title.c_str());
    }

    bool connect()
    {
        if (session && connected())
            return true;
        detach();
        capture.reset();
        hwnd = nullptr;
        HWND target = resolve_target();
        DWORD process = 0;
        if (!target || !GetWindowThreadProcessId(target, &process))
            return false;

        Capture next(MaaWin32ControllerCreate(target, MaaWin32ScreencapMethod_FramePool,
                                               MaaWin32InputMethod_None, MaaWin32InputMethod_None), MaaControllerDestroy);
        bool raw = true;
        if (!next || !MaaControllerSetOption(next.get(), MaaCtrlOption_ScreenshotUseRawSize, &raw, sizeof(raw))
            || !succeeded(next.get(), MaaControllerPostConnection(next.get())))
            return false;
        auto handle = MaaProtoInput_AttachWindow(target, nullptr, &config.input);
        if (!handle)
            return false;

        hwnd = target;
        pid = process;
        capture = std::move(next);
        session = handle;
        return true;
    }

    bool resume()
    {
        if (!same_target())
            return false;
        if (!session) {
            session = MaaProtoInput_AttachWindow(hwnd, nullptr, &config.input);
            if (!session)
                capture.reset();
        }
        return session != 0;
    }

    bool inactive()
    {
        if (!capture)
            return true;
        bool ok = succeeded(capture.get(), MaaControllerPostInactive(capture.get()));
        if (config.detach_on_inactive && !detach()) {
            capture.reset();
            return false;
        }
        return ok;
    }

    bool screencap(MaaImageBuffer* out)
    {
        return out && resume() && succeeded(capture.get(), MaaControllerPostScreencap(capture.get()))
               && MaaControllerCachedImage(capture.get(), out);
    }

    bool info(MaaStringBuffer* out) const
    {
        if (!out || !same_target())
            return false;
        auto text = std::format(
            R"({{"backend":"MaaProtoInput","screencap_method":"FramePool","hwnd":"0x{:X}","pid":{},"attached":{})",
            reinterpret_cast<uintptr_t>(hwnd), pid, session != 0);
        if (session) {
            MaaProtoStatus status {sizeof(status)};
            if (!MaaProtoInput_GetStatus(session, &status))
                return false;
            text += std::format(R"(,"client_width":{},"client_height":{},"physical_width":{},"physical_height":{},)"
                                R"("virtual_mouse_x":{},"virtual_mouse_y":{},"events":{})",
                                status.client_width, status.client_height, status.physical_width, status.physical_height,
                                status.virtual_mouse_x, status.virtual_mouse_y, status.synthesized_events_count);
        }
        text += '}';
        return MaaStringBufferSet(out, text.c_str());
    }
};

template<typename F>
MaaBool guarded(void* arg, F fn) noexcept
{
    if (!arg)
        return false;
    try {
        auto& c = *static_cast<Controller*>(arg);
        std::lock_guard lock(c.mutex);
        return std::invoke(fn, c);
    }
    catch (...) {
        return false;
    }
}

template<typename F, typename... Args>
MaaBool input(void* arg, F fn, Args... args)
{
    return guarded(arg, [&](Controller& c) { return c.resume() && fn(c.session, args...); });
}

MaaBool app(const char* intent, void*) { return !intent || !*intent; }

const MaaCustomControllerCallbacks callbacks {
    .connect = [](void* a) { return guarded(a, &Controller::connect); },
    .connected = [](void* a) { return guarded(a, &Controller::connected); },
    .request_uuid = [](void* a, MaaStringBuffer* out) {
        return guarded(a, [&](Controller& c) {
            // MaaFramework also asks for a UUID before executing the connection job.
            HWND target = c.hwnd ? c.hwnd : c.resolve_target();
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
    *instance = {&callbacks, sizeof(callbacks), new Controller(parse_config(json))};
    return true;
}
catch (...) {
    return false;
}

extern "C" MAA_PLUGIN_API void ReleaseCustomController(void* arg)
{
    delete static_cast<Controller*>(arg);
}
