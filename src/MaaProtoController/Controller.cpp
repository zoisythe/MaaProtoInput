#include "Config.h"
#include "Framework.h"
#include <atomic>
#include <format>
#include <mutex>

struct MaaProtoControllerInstance
{
    ControllerConfig config;
    Framework api;
    std::mutex lifecycle;
    std::atomic<MaaProtoSessionHandle> session {0};
    void* hwnd = nullptr;
    MaaProtoScreencapFn capture = nullptr;
    void* capture_arg = nullptr;
    MaaController* delegate = nullptr;
    bool owned = false;

    explicit MaaProtoControllerInstance(ControllerConfig c) : config(std::move(c)), hwnd(config.hwnd) {}

    ~MaaProtoControllerInstance()
    {
        detach();
        if (owned && delegate)
            api.MaaControllerDestroy(delegate);
    }

    bool detach()
    {
        auto handle = session.exchange(0);
        return !handle || MaaProtoInput_Detach(handle);
    }

    bool connect()
    {
        if (session && MaaProtoInput_IsConnected(session))
            return true;
        detach();
        void* target = config.hwnd;
        if (!target && (!config.class_name.empty() || !config.title.empty()))
            target = FindWindowW(config.class_name.empty() ? nullptr : config.class_name.c_str(),
                                 config.title.empty() ? nullptr : config.title.c_str());
        if (!target)
            return false;

        if (config.method) {
            api.resolve(config.runtime);
            if (!api.MaaWin32ControllerCreate || !api.MaaControllerDestroy)
                return false;
            if (delegate && target != hwnd) {
                api.MaaControllerDestroy(delegate);
                delegate = nullptr;
            }
            if (!delegate)
                delegate = api.MaaWin32ControllerCreate(target, *config.method, MaaWin32InputMethod_None, MaaWin32InputMethod_None);
            if (!delegate)
                return false;
            owned = true;
        }
        hwnd = target;
        if (owned) {
            MaaBool raw = true;
            if (!api.MaaControllerSetOption || !api.MaaControllerPostConnection || !api.MaaControllerWait
                || !api.MaaControllerSetOption(delegate, MaaCtrlOption_ScreenshotUseRawSize, &raw, sizeof(raw)))
                return false;
            auto id = api.MaaControllerPostConnection(delegate);
            if (id <= 0 || api.MaaControllerWait(delegate, id) != MaaStatus_Succeeded)
                return false;
        }
        session = MaaProtoInput_AttachWindow(hwnd, config.runtime.c_str(), &config.input);
        return session != 0;
    }

    bool write(MaaStringBuffer* buffer, const std::string& text)
    {
        api.resolve(config.runtime);
        return buffer && api.MaaStringBufferSet && api.MaaStringBufferSet(buffer, text.c_str());
    }

    bool info(MaaStringBuffer* out)
    {
        MaaProtoStatus s {};
        s.struct_size = sizeof(s);
        if (!out || !session || !MaaProtoInput_GetStatus(session, &s))
            return false;
        return write(out, std::format(
            R"({{"backend":"MaaProtoInput","hwnd":"0x{:X}","pid":{},"client_width":{},"client_height":{},)"
            R"("physical_width":{},"physical_height":{},"virtual_mouse_x":{},"virtual_mouse_y":{},"events":{}}})",
            s.target_hwnd, s.target_pid, s.client_width, s.client_height, s.physical_width, s.physical_height,
            s.virtual_mouse_x, s.virtual_mouse_y, s.synthesized_events_count));
    }
};

namespace {
using Instance = MaaProtoControllerInstance;

template<typename F>
MaaBool guarded(void* arg, F fn) noexcept
{
    if (!arg)
        return false;
    try {
        auto& inst = *static_cast<Instance*>(arg);
        std::lock_guard lock(inst.lifecycle);
        return fn(inst);
    }
    catch (...) {
        return false;
    }
}

template<typename F, typename... Args>
MaaBool input(void* arg, F fn, Args... args)
{
    return guarded(arg, [&](Instance& i) { return i.session && fn(i.session, args...); });
}

MaaBool app(const char* intent, void*) { return !intent || !*intent; }

const MaaCustomControllerCallbacks callbacks {
    .connect = [](void* a) { return guarded(a, [](Instance& i) { return i.connect(); }); },
    .connected = [](void* a) -> MaaBool {
        auto s = MaaProtoController_GetSession(static_cast<Instance*>(a));
        return s && MaaProtoInput_IsConnected(s);
    },
    .request_uuid = [](void* a, MaaStringBuffer* out) {
        return guarded(a, [&](Instance& i) {
            return i.write(out, std::format("MaaProtoInput:0x{:X}", reinterpret_cast<uintptr_t>(i.hwnd)));
        });
    },
    .get_features = [](void* a) -> MaaControllerFeature { return a ? static_cast<Instance*>(a)->config.features : 0; },
    .start_app = app,
    .stop_app = app,
    .screencap = [](void* a, MaaImageBuffer* out) -> MaaBool {
        if (!a || !out)
            return false;
        auto* inst = static_cast<Instance*>(a);
        if (inst->capture) {
            try { return inst->capture(inst->capture_arg, out); }
            catch (...) { return false; }
        }
        return guarded(a, [&](Instance& i) { return i.delegate && i.api.capture(i.delegate, out); });
    },
    .click = [](int x, int y, void* a) {
        return guarded(a, [&](Instance& i) {
            return i.session && MaaProtoInput_Click(i.session, x, y, MaaProtoMouseButton_Left, i.config.hold_ms);
        });
    },
    .swipe = [](int x, int y, int x2, int y2, int ms, void* a) {
        return input(a, MaaProtoInput_Swipe, x, y, x2, y2, ms, MaaProtoMouseButton_Left);
    },
    .touch_down = [](int c, int x, int y, int p, void* a) { return input(a, MaaProtoInput_TouchDown, c, x, y, p); },
    .touch_move = [](int c, int x, int y, int p, void* a) { return input(a, MaaProtoInput_TouchMove, c, x, y, p); },
    .touch_up = [](int c, void* a) { return input(a, MaaProtoInput_TouchUp, c); },
    .click_key = [](int key, void* a) {
        return guarded(a, [&](Instance& i) { return i.session && MaaProtoInput_ClickKey(i.session, key, i.config.hold_ms); });
    },
    .input_text = [](const char* text, void* a) -> MaaBool { return text && input(a, MaaProtoInput_InputText, text); },
    .key_down = [](int key, void* a) { return input(a, MaaProtoInput_KeyDown, key); },
    .key_up = [](int key, void* a) { return input(a, MaaProtoInput_KeyUp, key); },
    .scroll = [](int x, int y, void* a) { return input(a, MaaProtoInput_Scroll, x, y); },
    .relative_move = [](int x, int y, void* a) { return input(a, MaaProtoInput_RelativeMove, x, y); },
    .shell = nullptr,
    .inactive = [](void* a) { return guarded(a, [](Instance& i) { return !i.config.detach_on_inactive || i.detach(); }); },
    .get_info = [](void* a, MaaStringBuffer* out) { return guarded(a, [&](Instance& i) { return i.info(out); }); },
};
}

Instance* MaaProtoController_Create(void* hwnd, const wchar_t* runtime, const MaaProtoConfig* config,
                                    MaaProtoScreencapFn fn, void* arg)
try {
    ControllerConfig c;
    c.hwnd = hwnd;
    if (runtime)
        c.runtime = runtime;
    if (config) {
        if (config->struct_size < sizeof(*config))
            return nullptr;
        c.input = *config;
        c.input.struct_size = sizeof(c.input);
    }
    auto* inst = new Instance(std::move(c));
    inst->capture = fn;
    inst->capture_arg = arg;
    return inst;
}
catch (...) { return nullptr; }

Instance* MaaProtoController_CreateWithMaaScreencap(void* hwnd, const wchar_t* runtime, const MaaProtoConfig* config,
                                                     MaaController* ctrl, uint8_t own)
try {
    std::unique_ptr<Instance> inst(MaaProtoController_Create(hwnd, runtime, config, nullptr, nullptr));
    if (!ctrl || !inst)
        return nullptr;
    inst->api.resolve(inst->config.runtime);
    if (!inst->api.module || (own && !inst->api.MaaControllerDestroy))
        return nullptr;
    inst->delegate = ctrl;
    inst->owned = own != 0;
    return inst.release();
}
catch (...) { return nullptr; }

Instance* MaaProtoController_CreateFromJson(const char* json)
try { return json ? new Instance(parse_config(json)) : nullptr; }
catch (...) { return nullptr; }

void MaaProtoController_Destroy(Instance* inst) { delete inst; }
const MaaCustomControllerCallbacks* MaaProtoController_GetCallbacks(const Instance* inst) { return inst ? &callbacks : nullptr; }
void* MaaProtoController_GetCallbackArg(Instance* inst) { return inst; }
MaaProtoSessionHandle MaaProtoController_GetSession(const Instance* inst) { return inst ? inst->session.load() : 0; }

MaaController* MaaProtoController_CreateMaaController(Instance* inst)
try {
    if (!inst)
        return nullptr;
    {
        std::lock_guard lock(inst->lifecycle);
        inst->api.resolve(inst->config.runtime);
    }
    auto create = inst->api.MaaCustomControllerCreateV2;
    return create ? create(&callbacks, inst, MAA_CUSTOM_CONTROLLER_ABI_VERSION, sizeof(callbacks)) : nullptr;
}
catch (...) { return nullptr; }
