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

local runtime_targets = {
    "ProtoInputLoader32", "ProtoInputLoader64",
    "ProtoInputHooks32", "ProtoInputHooks64",
    "ProtoInputIJ32", "ProtoInputIJ64",
    "ProtoInputIJP32", "ProtoInputIJP64"
}

target("TestSandbox")
    set_kind("binary")
    set_arch("x64")
    set_targetdir(bin_dir)
    add_deps("ProtoInputLoader64")
    add_deps("ProtoInputIJ64", "ProtoInputIJP64", "ProtoInputHooks64", {inherit = false})
    add_files("src/TestSandbox/*.cpp")
    add_syslinks("user32", "gdi32", "shcore")
    add_ldflags("/SUBSYSTEM:CONSOLE", {force = true})
    add_tests("self-test", {runargs = {"--self-test"}})
target_end()

target("dist")
    set_kind("phony")
    set_default(false)
    add_deps(runtime_targets, {inherit = false})
    on_build(function (target)
        import("scripts.package").main(target, runtime_targets)
    end)
target_end()
