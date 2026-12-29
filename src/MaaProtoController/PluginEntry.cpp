#include "MaaProtoController.h"

extern "C" MAA_PLUGIN_API uint32_t GetApiVersion(void) noexcept
{
    return MAA_CUSTOM_CONTROLLER_PLUGIN_API_VERSION;
}

extern "C" MAA_PLUGIN_API MaaBool CreateCustomController(
    const char* config_json, MaaCustomControllerPluginInstance* instance) noexcept
{
    if (!config_json || !instance || instance->callbacks || instance->callbacks_size || instance->controller_arg)
        return false;

    auto* ctrl = MaaProtoController_CreateFromJson(config_json);
    if (!ctrl)
        return false;
    *instance = { MaaProtoController_GetCallbacks(ctrl), sizeof(MaaCustomControllerCallbacks),
                  MaaProtoController_GetCallbackArg(ctrl) };
    return true;
}

extern "C" MAA_PLUGIN_API void ReleaseCustomController(void* controller_arg) noexcept
{
    MaaProtoController_Destroy(static_cast<MaaProtoControllerInstance*>(controller_arg));
}
