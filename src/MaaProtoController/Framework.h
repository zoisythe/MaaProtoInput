#pragma once
#include "MaaProtoController.h"
#include <Windows.h>
#include <string>
#include <memory>

struct Framework
{
    HMODULE module = nullptr;

    MaaProtoStringBufferSetFn MaaStringBufferSet {};
    MaaProtoStringBufferSetExFn MaaStringBufferSetEx {};
    void* (*MaaImageBufferGetRawData)(const MaaImageBuffer*) {};
    int32_t (*MaaImageBufferWidth)(const MaaImageBuffer*) {};
    int32_t (*MaaImageBufferHeight)(const MaaImageBuffer*) {};
    int32_t (*MaaImageBufferType)(const MaaImageBuffer*) {};
    MaaBool (*MaaImageBufferSetRawData)(MaaImageBuffer*, void*, int32_t, int32_t, int32_t) {};
    uint8_t* (*MaaImageBufferGetEncoded)(const MaaImageBuffer*) {};
    MaaSize (*MaaImageBufferGetEncodedSize)(const MaaImageBuffer*) {};
    MaaBool (*MaaImageBufferSetEncoded)(MaaImageBuffer*, uint8_t*, MaaSize) {};
    MaaController* (*MaaWin32ControllerCreate)(void*, MaaWin32ScreencapMethod, MaaWin32InputMethod, MaaWin32InputMethod) {};
    void (*MaaControllerDestroy)(MaaController*) {};
    MaaBool (*MaaControllerSetOption)(MaaController*, MaaCtrlOption, MaaOptionValue, MaaOptionValueSize) {};
    MaaCtrlId (*MaaControllerPostConnection)(MaaController*) {};
    MaaCtrlId (*MaaControllerPostScreencap)(MaaController*) {};
    MaaStatus (*MaaControllerWait)(const MaaController*, MaaCtrlId) {};
    MaaBool (*MaaControllerCachedImage)(const MaaController*, MaaImageBuffer*) {};
    MaaImageBuffer* (*MaaImageBufferCreate)() {};
    void (*MaaImageBufferDestroy)(MaaImageBuffer*) {};
    MaaController* (*MaaCustomControllerCreateV2)(const MaaCustomControllerCallbacks*, void*, uint32_t, MaaSize) {};

    Framework() = default;
    Framework(const Framework&) = delete;
    ~Framework()
    {
        if (module)
            FreeLibrary(module);
    }

    void resolve(const std::wstring& runtime)
    {
        if (module)
            return;
        // Hold a reference even when another adapter loaded the DLL first.
        if (GetModuleHandleW(L"MaaFramework.dll"))
            GetModuleHandleExW(0, L"MaaFramework.dll", &module);
        if (!module && !runtime.empty())
            module = LoadLibraryW((runtime + L"\\MaaFramework.dll").c_str());
        if (!module)
            return;

#define RESOLVE(name) name = reinterpret_cast<decltype(name)>(GetProcAddress(module, #name))
        RESOLVE(MaaStringBufferSet);
        RESOLVE(MaaStringBufferSetEx);
        RESOLVE(MaaImageBufferGetRawData);
        RESOLVE(MaaImageBufferWidth);
        RESOLVE(MaaImageBufferHeight);
        RESOLVE(MaaImageBufferType);
        RESOLVE(MaaImageBufferSetRawData);
        RESOLVE(MaaImageBufferGetEncoded);
        RESOLVE(MaaImageBufferGetEncodedSize);
        RESOLVE(MaaImageBufferSetEncoded);
        RESOLVE(MaaWin32ControllerCreate);
        RESOLVE(MaaControllerDestroy);
        RESOLVE(MaaControllerSetOption);
        RESOLVE(MaaControllerPostConnection);
        RESOLVE(MaaControllerPostScreencap);
        RESOLVE(MaaControllerWait);
        RESOLVE(MaaControllerCachedImage);
        RESOLVE(MaaImageBufferCreate);
        RESOLVE(MaaImageBufferDestroy);
        RESOLVE(MaaCustomControllerCreateV2);
#undef RESOLVE
    }

    bool capture(MaaController* ctrl, MaaImageBuffer* out) const
    {
        if (!MaaControllerPostScreencap || !MaaControllerWait || !MaaControllerCachedImage
            || !MaaImageBufferCreate || !MaaImageBufferDestroy)
            return false;
        auto id = MaaControllerPostScreencap(ctrl);
        if (id <= 0 || MaaControllerWait(ctrl, id) != MaaStatus_Succeeded)
            return false;
        std::unique_ptr<MaaImageBuffer, decltype(MaaImageBufferDestroy)> scratch(MaaImageBufferCreate(), MaaImageBufferDestroy);
        auto* image = scratch.get();
        if (!image || !MaaControllerCachedImage(ctrl, image))
            return false;
        if (MaaImageBufferGetRawData && MaaImageBufferWidth && MaaImageBufferHeight
            && MaaImageBufferType && MaaImageBufferSetRawData) {
            auto* raw = MaaImageBufferGetRawData(image);
            auto w = MaaImageBufferWidth(image), h = MaaImageBufferHeight(image);
            if (raw && w > 0 && h > 0)
                return MaaImageBufferSetRawData(out, raw, w, h, MaaImageBufferType(image));
        }
        if (!MaaImageBufferGetEncoded || !MaaImageBufferGetEncodedSize || !MaaImageBufferSetEncoded)
            return false;
        auto* bytes = MaaImageBufferGetEncoded(image);
        auto size = MaaImageBufferGetEncodedSize(image);
        return bytes && size && MaaImageBufferSetEncoded(out, bytes, size);
    }
};
