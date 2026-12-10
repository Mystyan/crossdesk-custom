package("rust")
    set_kind("toolchain")
    set_homepage("https://rust-lang.org")
    set_description("Rust is a general-purpose programming language emphasizing performance, type safety, and concurrency.")

    add_versions("1.95.0", "")
    add_configs("std_target", {description = "Additional Rust standard library target", type = "string"})

    add_deps("ca-certificates", {host = true, private = true})
    add_deps("rustup", {host = true, private = true, system = false})

    on_install(function(package)
        import("core.tools.rustc.target_triple")

        local host_target = assert(target_triple(package:plat(), package:arch()),
            "failed to determine the Rust host target triple")
        local version = package:version():shortstr()
        local toolchain_name = version .. "-" .. host_target
        local rustup_home = assert(os.getenv("RUSTUP_HOME"), "cannot find rustup home")
        local rustup_home_default = rustup_home
        if is_host("windows") then
            -- The Windows runner cannot rename rustup's partial downloads on
            -- its D: cache drive; install the toolchain on the system drive.
            rustup_home = path.join(os.getenv("USERPROFILE") or "C:\\",
                "crossdesk-rustup")
            os.setenv("RUSTUP_HOME", rustup_home)
        end

        local args = {"install", "--no-self-update", toolchain_name}
        if package:config("std_target") then
            table.join2(args, {"--target", package:config("std_target")})
        end
        os.vrunv("rustup", args)
        os.vmv(path.join(rustup_home, "toolchains", toolchain_name, "*"), package:installdir())

        -- Keep the Xmake-managed toolchain isolated from rustup after installation.
        os.vrm(path.join(rustup_home, "toolchains", toolchain_name))
        os.vrm(path.join(rustup_home, "update-hashes", toolchain_name))

        if is_host("windows") then
            -- Slint's CMake build discovers Rust through rustup, so expose the
            -- relocated toolchain as the default toolchain in the package home.
            os.setenv("RUSTUP_HOME", rustup_home_default)
            os.vrunv("rustup", {"toolchain", "link", "crossdesk", package:installdir()})
            os.vrunv("rustup", {"default", "crossdesk"})
        end

        package:addenv("RC", "bin/rustc" .. (is_host("windows") and ".exe" or ""))
        package:mark_as_pathenv("RC")
    end)

    on_test(function(package)
        os.vrun("cargo --version")
        os.vrun("rustc --version")
    end)
package_end()
