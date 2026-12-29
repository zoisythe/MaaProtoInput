#pragma once

#include "MaaFrameworkCompat/MaaCustomControllerABI.h"
#include "MaaProtoInput.h"

#ifdef MAAPROTOCONTROLLER_EXPORTS
#define MAAPROTOCONTROLLER_API __declspec(dllexport)
#else
#define MAAPROTOCONTROLLER_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MaaProtoControllerInstance MaaProtoControllerInstance;
typedef MaaBool (*MaaProtoScreencapFn)(void* screencap_arg, MaaImageBuffer* buffer);
typedef MaaBool (MAA_COMPAT_CALL *MaaProtoStringBufferSetFn)(MaaStringBuffer*, const char*);
typedef MaaBool (MAA_COMPAT_CALL *MaaProtoStringBufferSetExFn)(MaaStringBuffer*, const char*, MaaSize);

// Creation copies configuration. Connection and attachment are deferred to connect().
MAAPROTOCONTROLLER_API MaaProtoControllerInstance* MaaProtoController_Create(
    void* hwnd, const wchar_t* runtime_dir, const MaaProtoConfig* input_config,
    MaaProtoScreencapFn screencap_fn, void* screencap_arg);

// Borrowed controllers must be connected by their owner. Ownership transfers only on success.
MAAPROTOCONTROLLER_API MaaProtoControllerInstance* MaaProtoController_CreateWithMaaScreencap(
    void* hwnd, const wchar_t* runtime_dir, const MaaProtoConfig* input_config,
    MaaController* borrowed_screencap_ctrl, uint8_t take_ownership);
MAAPROTOCONTROLLER_API MaaProtoControllerInstance* MaaProtoController_CreateFromJson(const char* config_json);
MAAPROTOCONTROLLER_API void MaaProtoController_Destroy(MaaProtoControllerInstance* inst);
MAAPROTOCONTROLLER_API const MaaCustomControllerCallbacks* MaaProtoController_GetCallbacks(const MaaProtoControllerInstance* inst);
MAAPROTOCONTROLLER_API void* MaaProtoController_GetCallbackArg(MaaProtoControllerInstance* inst);
MAAPROTOCONTROLLER_API MaaProtoSessionHandle MaaProtoController_GetSession(const MaaProtoControllerInstance* inst);

// Destroy the returned controller with MaaControllerDestroy before destroying inst.
// Finish all outstanding operations before destroying either object.
MAAPROTOCONTROLLER_API MaaController* MaaProtoController_CreateMaaController(MaaProtoControllerInstance* inst);

#ifdef __cplusplus
}
#endif
