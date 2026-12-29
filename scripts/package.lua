-- Assemble a clean end-user release archive without build artifacts, tests, or duplicate MaaFramework runtime.
function main(target)
    import("core.project.config")
    import("proto")

    assert(config.mode() == "release", "Configure with xmake f -m release before packaging")
    local dirs = proto.resolve(false, config.get("proto_strict") ~= false)

    local version = target:version()
    local bundle = "MaaProtoInput-" .. version .. "-win-x64"
    local out = path.absolute(path.join(config.builddir(), "dist"))
    local stage_root = path.join(out, "stage")
    local root = path.join(stage_root, bundle)
    os.tryrm(root)

    local files = {}
    local function stage(source, relative)
        assert(os.isfile(source), "Missing release input: %s", source)
        local dest = path.join(root, relative)
        os.mkdir(path.directory(dest))
        os.cp(source, dest)
        table.insert(files, bundle .. "/" .. relative)
    end

    local ctrl_dll = target:dep("MaaProtoController"):targetfile()
    local cli_exe = target:dep("MaaProtoInputCli"):targetfile()

    stage(ctrl_dll, "controllers/" .. path.filename(ctrl_dll))
    for _, file in ipairs(proto.runtime_files()) do
        stage(path.join(dirs.runtime, "bin", file), "controllers/" .. file)
    end

    stage(cli_exe, "tools/" .. path.filename(cli_exe))
    stage("config/default.json", "config/default.json")
    stage("examples/interface.json", "examples/interface.json")
    stage("examples/controller.py", "examples/controller.py")

    stage("LICENSE", "LICENSE")
    stage("README.md", "README.md")
    stage(path.join(dirs.runtime, "NOTICE.md"), "NOTICE.md")
    for _, lic in ipairs({"EasyHook.txt", "LGPL-2.1.txt", "udis86.txt"}) do
        stage(path.join(dirs.runtime, "licenses", lic), "licenses/" .. lic)
    end

    local name = bundle .. ".zip"
    local archive = path.join(out, name)
    os.tryrm(archive)
    os.vrunv("tar.exe", table.join({"-a", "-cf", archive, "-C", stage_root}, files))
    io.writefile(path.join(out, "SHA256SUMS"), hash.sha256(archive) .. "  " .. name .. "\n")
    print("Packaged %s", archive)
end
