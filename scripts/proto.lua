-- Consume the versioned pair produced by the engine's dist target.
function read_lock()
    import("core.base.json")
    local lockfile = path.join(os.projectdir(), "proto.lock.json")
    assert(os.isfile(lockfile), "Missing %s", lockfile)
    return json.loadfile(lockfile)
end

function resolve(headers_only, strict)
    import("core.project.config")
    local lock = read_lock()
    local version = assert(lock.version, "Missing version in proto.lock.json")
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
        assert(os.isfile(archive), "Missing %s", archive)
        local actual = hash.sha256(archive)
        assert(sums[name] == actual, "Corrupt %s (does not match SHA256SUMS)", archive)
        if strict then
            local pinned = lock[kind .. "_sha256"]
            assert(pinned == actual,
                "Digest mismatch for %s against proto.lock.json (expected %s, got %s). Update proto.lock.json or pass --proto_strict=false.",
                name, tostring(pinned), actual)
        end
        local dir = path.absolute(path.join(config.builddir(), "proto", kind, actual))
        local stamp = path.join(dir, ".extracted")
        if not os.isfile(stamp) then
            os.mkdir(dir)
            os.vrunv("tar.exe", {"-xf", archive, "-C", dir})
            io.writefile(stamp, name)
        end
        dirs[kind] = dir
    end
    return dirs, lock
end

function prepare(target, headers_only)
    import("core.project.config")
    local strict = config.get("proto_strict") == true
    local dirs = resolve(headers_only, strict)
    target:add("includedirs", path.join(dirs.sdk, "include"), {public = true})
    if not headers_only then
        target:add("linkdirs", path.join(dirs.sdk, "lib"))
        target:add("links", "ProtoInputLoader64")
        target:data_set("runtime", dirs.runtime)
    end
end

function runtime_files()
    return {
        "ProtoInputLoader64.dll",
        "ProtoInputHooks32.dll", "ProtoInputHooks64.dll",
        "ProtoInputIJ32.exe", "ProtoInputIJ64.exe",
        "ProtoInputIJP32.dll", "ProtoInputIJP64.dll",
    }
end

function deploy(target)
    local root = target:data("runtime")
    os.tryrm(path.join(target:targetdir(), "ProtoInputLoader32.dll"))
    for _, file in ipairs(runtime_files()) do
        os.cp(path.join(root, "bin", file), target:targetdir())
    end
    os.cp(path.join(root, "licenses"), target:targetdir())
    os.cp(path.join(root, "LICENSE"), target:targetdir())
    os.cp(path.join(root, "NOTICE.md"), target:targetdir())
end
