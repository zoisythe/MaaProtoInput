-- Consume the versioned pair produced by the engine's dist target.
local version = "2.0.0"

function prepare(target, headers_only)
    import("core.project.config")
    local dist = path.absolute(config.get("proto_dist"))
    local manifest = path.join(dist, "SHA256SUMS")
    assert(os.isfile(manifest), "Missing %s. Build dist on proto or set --proto_dist=...", manifest)
    local sums = {}
    for line in io.lines(manifest) do
        local digest, filename = line:match("^(%x+)%s+(%S+)")
        if filename then sums[filename] = digest end
    end
    local dirs = {}
    local kinds = headers_only and {"sdk"} or {"sdk", "runtime"}
    for _, kind in ipairs(kinds) do
        local name = "MaaProtoInput-" .. kind .. "-" .. version .. "-windows.zip"
        local archive = path.join(dist, name)
        assert(os.isfile(archive) and sums[name] == hash.sha256(archive), "Missing or corrupt %s", archive)
        local dir = path.absolute(path.join(config.builddir(), "proto", kind, sums[name]))
        local stamp = path.join(dir, ".extracted")
        if not os.isfile(stamp) then
            os.mkdir(dir)
            os.vrunv("tar.exe", {"-xf", archive, "-C", dir})
            io.writefile(stamp, name)
        end
        dirs[kind] = dir
    end
    target:add("includedirs", path.join(dirs.sdk, "include"), {public = true})
    if not headers_only then
        target:add("linkdirs", path.join(dirs.sdk, "lib"))
        target:add("links", "ProtoInputLoader64")
        target:data_set("runtime", dirs.runtime)
    end
end

function deploy(target)
    local root = target:data("runtime")
    local files = {
        "ProtoInputLoader64.dll",
        "ProtoInputHooks32.dll", "ProtoInputHooks64.dll",
        "ProtoInputIJ32.exe", "ProtoInputIJ64.exe",
        "ProtoInputIJP32.dll", "ProtoInputIJP64.dll",
    }
    os.tryrm(path.join(target:targetdir(), "ProtoInputLoader32.dll"))
    for _, file in ipairs(files) do
        os.cp(path.join(root, "bin", file), target:targetdir())
    end
    os.cp(path.join(root, "licenses"), target:targetdir())
    os.cp(path.join(root, "LICENSE"), target:targetdir())
    os.cp(path.join(root, "NOTICE.md"), target:targetdir())
end
