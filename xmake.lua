set_project("MaaProtoInput")
set_version("2.0.0")
set_xmakever("2.9.0")

add_rules("mode.debug", "mode.release")

set_allowedplats("windows")
set_defaultplat("windows")
set_defaultarchs("x64")

set_toolchains("clang-cl")
set_languages("c11", "c++20")
set_runtimes(is_mode("debug") and "MTd" or "MT")

add_defines("UNICODE", "_UNICODE", "_CRT_SECURE_NO_WARNINGS", "NOMINMAX")
add_includedirs("lib/compat/atl", "include", "src/ProtoInput/Common")
if is_mode("release") then
    add_defines("NDEBUG")
end

-- Silence noisy legacy C/C++ warnings in bundled third-party code under Clang-CL
local common_clang_warnings = {
    "-Wno-unused-parameter",
    "-Wno-unused-variable",
    "-Wno-unused-but-set-variable",
    "-Wno-unused-function",
    "-Wno-unused-private-field",
    "-Wno-microsoft-enum-value",
    "-Wno-microsoft-cast",
    "-Wno-microsoft-goto",
    "-Wno-microsoft-anon-tag",
    "-Wno-microsoft-extra-qualification",
    "-Wno-microsoft-include",
    "-Wno-nonportable-include-path",
    "-Wno-pragma-pack",
    "-Wno-deprecated-declarations",
    "-Wno-switch",
    "-Wno-sign-compare",
    "-Wno-reorder-ctor",
    "-Wno-missing-field-initializers",
    "-Wno-nontrivial-memcall",
    "-Wno-format",
    "-Wno-dangling-else",
    "-Wno-multichar",
    "-Wno-deprecated-this-capture",
    "-Wno-deprecated-enum-enum-conversion",
    "-Wno-pragma-once-outside-header",
    "-Wno-writable-strings",
    "-Wno-macro-redefined",
    "-Wno-unused-command-line-argument",
    "-Wno-microsoft-enum-forward-reference",
    "-Wno-parentheses",
    "-Wno-ignored-attributes",
    "-Wno-void-pointer-to-int-cast",
    "-Wno-int-to-void-pointer-cast"
}
add_cxflags(common_clang_warnings, {force = true})
add_cxxflags("/EHsc", "/utf-8")

local bin_dir = "$(builddir)/bin/$(mode)"
local function inter_dir(suffix)
    return "$(builddir)/intermediate/$(mode)/" .. suffix
end

local arch_specs = {
    { suffix = "32", arch = "x86" },
    { suffix = "64", arch = "x64" }
}

for _, spec in ipairs(arch_specs) do
    local sfx = spec.suffix
    local arch = spec.arch
    local is_x86 = (arch == "x86")

    target("EasyHook" .. sfx)
        set_kind("static")
        set_arch(arch)
        set_targetdir(inter_dir(sfx))
        add_includedirs("lib/EasyHook/Public", {public = true})
        add_includedirs(
            "lib/EasyHook",
            "lib/EasyHook/DriverShared",
            "lib/EasyHook/EasyHookDll",
            "lib/compat/netfx"
        )
        add_defines("WIN32", "_WINDOWS", "_USRDLL", "_ALLOW_RTCc_IN_STL")
        add_cflags("/Gz", {force = true})
        add_cxxflags("/Gz", "/EHa", {force = true})

        add_files("lib/EasyHook/DriverShared/Disassembler/libudis86/*.c")

        add_files(
            "lib/EasyHook/EasyHookDll/LocalHook/debug.cpp",
            "lib/EasyHook/EasyHookDll/RemoteHook/driver.cpp",
            "lib/EasyHook/EasyHookDll/RemoteHook/entry.cpp"
        )

        add_files(
            "lib/EasyHook/EasyHookDll/dllmain.c",
            "lib/EasyHook/EasyHookDll/LocalHook/acl.c",
            "lib/EasyHook/EasyHookDll/RemoteHook/service.c",
            "lib/EasyHook/EasyHookDll/RemoteHook/stealth.c",
            "lib/EasyHook/EasyHookDll/RemoteHook/thread.c",
            "lib/EasyHook/EasyHookDll/Rtl/file.c",
            "lib/EasyHook/EasyHookDll/Rtl/memory.c",
            "lib/EasyHook/DriverShared/LocalHook/alloc.c",
            "lib/EasyHook/DriverShared/LocalHook/barrier.c",
            "lib/EasyHook/DriverShared/LocalHook/caller.c",
            "lib/EasyHook/DriverShared/LocalHook/install.c",
            "lib/EasyHook/DriverShared/LocalHook/reloc.c",
            "lib/EasyHook/DriverShared/LocalHook/uninstall.c",
            "lib/EasyHook/DriverShared/Rtl/error.c",
            "lib/EasyHook/DriverShared/Rtl/string.c",
            {sourcekind = "cxx"}
        )

        if is_x86 then
            add_files("lib/EasyHook/DriverShared/ASM/HookSpecific_x86.asm")
        else
            add_files("lib/EasyHook/DriverShared/ASM/HookSpecific_x64.asm")
        end

        add_syslinks("Aux_ulib", "psapi", "advapi32", "user32", "shell32", "ole32", {public = true})
    target_end()

    target("ProtoInputIJP" .. sfx)
        set_kind("shared")
        set_arch(arch)
        set_targetdir(bin_dir)
        add_deps("EasyHook" .. sfx)
        add_includedirs("src/ProtoInput/ProtoInputInjectorProxy/include", {public = true})
        add_files("src/ProtoInput/ProtoInputInjectorProxy/*.cpp")
        add_defines("PROTOINPUTINJECTORPROXY_EXPORTS", "_WINDOWS", "_USRDLL")
        if is_x86 then
            add_defines("WIN32")
            add_shflags("/SAFESEH:NO", {force = true})
        end
    target_end()

    target("ProtoInputIJ" .. sfx)
        set_kind("binary")
        set_arch(arch)
        set_targetdir(bin_dir)
        add_deps("EasyHook" .. sfx, "ProtoInputIJP" .. sfx)
        add_files("src/ProtoInput/ProtoInputInjector/Main.cpp")
        add_defines("_CONSOLE")
        if is_x86 then
            add_defines("WIN32")
            add_ldflags("/SUBSYSTEM:WINDOWS", "/SAFESEH:NO", {force = true})
        else
            add_ldflags("/SUBSYSTEM:WINDOWS", {force = true})
        end
    target_end()

    target("ProtoInputHooks" .. sfx)
        set_kind("shared")
        set_arch(arch)
        set_targetdir(bin_dir)
        add_deps("EasyHook" .. sfx)
        add_includedirs("src/ProtoInput/ProtoInputHooks")
        add_files("src/ProtoInput/ProtoInputHooks/*.cpp")
        add_defines("PROTOINPUTHOOKS_EXPORTS", "_WINDOWS", "_USRDLL")
        add_syslinks("shcore", "gdi32", "user32", "shell32", "advapi32")
        if is_x86 then
            add_defines("WIN32")
            add_shflags("/SAFESEH:NO", {force = true})
        end
    target_end()

    target("ProtoInputLoader" .. sfx)
        set_kind("shared")
        set_arch(arch)
        set_targetdir(bin_dir)
        add_deps("EasyHook" .. sfx)
        add_includedirs("src/ProtoInput/ProtoInputLoader")
        add_files("src/ProtoInput/ProtoInputLoader/*.cpp")
        add_defines("PROTOINPUTLOADER_EXPORTS", "_WINDOWS", "_USRDLL")
        add_syslinks("user32", "shcore", "advapi32", "shell32")
        if is_x86 then
            add_defines("WIN32", "_X86_")
            add_shflags("/SAFESEH:NO", {force = true})
        else
            add_defines("_AMD64_")
        end
    target_end()
end

target("ImguiGlew64")
    set_kind("static")
    set_arch("x64")
    set_targetdir(inter_dir("64"))
    add_includedirs("lib/imgui", "lib/glew/include", {public = true})
    add_defines(
        "GLEW_STATIC",
        "GLEW_NO_GLU",
        "IMGUI_IMPL_OPENGL_LOADER_GLEW",
        "IMGUI_IMPL_WIN32_DISABLE_GAMEPAD",
        "IMGUI_IMPL_WIN32_DISABLE_LINKING_XINPUT",
        {public = true}
    )
    add_files("lib/glew/src/glew.c")
    add_files(
        "lib/imgui/imgui.cpp",
        "lib/imgui/imgui_demo.cpp",
        "lib/imgui/imgui_draw.cpp",
        "lib/imgui/imgui_tables.cpp",
        "lib/imgui/imgui_widgets.cpp",
        "lib/imgui/backends/imgui_impl_win32.cpp",
        "lib/imgui/backends/imgui_impl_opengl3.cpp"
    )
    add_syslinks("opengl32", "gdi32", "user32", "imm32", {public = true})
target_end()

target("MaaProtoController")
    set_kind("shared")
    set_arch("x64")
    set_targetdir(bin_dir)
    add_deps("ProtoInputLoader64")
    add_deps(
        "ProtoInputLoader32",
        "ProtoInputHooks32",
        "ProtoInputHooks64",
        "ProtoInputIJ32",
        "ProtoInputIJ64",
        "ProtoInputIJP32",
        "ProtoInputIJP64",
        {inherit = false}
    )
    add_includedirs("src/MaaProtoController")
    add_files("src/MaaProtoController/*.cpp")
    add_defines("MAAPROTOCONTROLLER_EXPORTS", "MAA_PLUGIN_EXPORTS", "_WINDOWS", "_USRDLL")
    add_syslinks("user32", "kernel32")
target_end()

target("ProtoInputHost")
    set_kind("binary")
    set_arch("x64")
    set_targetdir(bin_dir)
    add_deps("ProtoInputLoader64", "ImguiGlew64")
    add_deps(
        "MaaProtoController",
        "ProtoInputLoader32",
        "ProtoInputHooks32",
        "ProtoInputHooks64",
        "ProtoInputIJ32",
        "ProtoInputIJ64",
        "ProtoInputIJP32",
        "ProtoInputIJP64",
        {inherit = false}
    )
    add_includedirs("src/ProtoInput/ProtoInputHost")
    add_files("src/ProtoInput/ProtoInputHost/*.cpp", "src/ProtoInput/ProtoInputHost/ProtoInputHost.rc")
    add_defines("_CONSOLE")
    add_syslinks("opengl32", "comdlg32", "gdi32", "user32", "shell32", "shcore", "dwmapi")
    add_ldflags("/SUBSYSTEM:WINDOWS", {force = true})
target_end()

target("TestSandbox")
    set_kind("binary")
    set_arch("x64")
    set_targetdir(bin_dir)
    add_deps("ProtoInputLoader64", "MaaProtoController")
    add_files("src/TestSandbox/*.cpp")
    add_syslinks("user32", "gdi32", "shcore")
    add_ldflags("/SUBSYSTEM:CONSOLE", {force = true})
target_end()
