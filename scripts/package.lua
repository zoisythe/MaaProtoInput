-- Only the files explicitly copied below enter an archive, even after an incremental build.
function main(target, runtime_targets)
    import("core.project.config")
    assert(config.mode() == "release", "Configure with xmake f -m release before packaging")
    local out = path.absolute(path.join(config.builddir(), "dist"))
    local checksums = {}
    for _, kind in ipairs({"sdk", "runtime"}) do
        local root = path.join(out, kind)
        local files = {}
        local function stage(source, relative)
            local dest = path.join(root, relative)
            os.mkdir(path.directory(dest))
            os.cp(source, dest)
            table.insert(files, relative)
        end

        stage("LICENSE", "LICENSE")
        stage("NOTICE.md", "NOTICE.md")
        stage("lib/EasyHook/LICENSE", "licenses/EasyHook.txt")
        stage("lib/EasyHook/DriverShared/Disassembler/udis86-LICENSE.txt", "licenses/udis86.txt")
        stage("licenses/LGPL-2.1.txt", "licenses/LGPL-2.1.txt")
        if kind == "sdk" then
            stage("include/MaaProtoInput.h", "include/MaaProtoInput.h")
            for _, name in ipairs({"ProtoInputLoader32", "ProtoInputLoader64"}) do
                stage(path.join(target:dep(name):targetdir(), name .. ".lib"), "lib/" .. name .. ".lib")
            end
        else
            for _, name in ipairs(runtime_targets) do
                local file = target:dep(name):targetfile()
                stage(file, "bin/" .. path.filename(file))
            end
        end

        local name = "MaaProtoInput-" .. kind .. "-" .. target:version() .. "-windows.zip"
        local archive = path.join(out, name)
        os.vrunv("tar.exe", table.join({"-a", "-cf", archive, "-C", root}, files))
        table.insert(checksums, hash.sha256(archive) .. "  " .. name)
        print("Packaged %s", archive)
    end
    io.writefile(path.join(out, "SHA256SUMS"), table.concat(checksums, "\n") .. "\n")
end
