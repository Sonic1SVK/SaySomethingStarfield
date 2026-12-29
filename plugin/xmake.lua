set_xmakever("3.0.0")
set_project("SaySomethingStarfield")
set_version("1.4.1")
set_arch("x64")
set_languages("c++23")
add_rules("mode.release")
includes("external/commonlibsf")
add_requires("zlib")

target("SaySomethingStarfield")
    -- Use the base plugin rule for the DLL kind + version resource only.
    -- commonlibsf.plugin would also generate commonlibsf-plugin.cpp with a
    -- hardcoded SFSE::RUNTIME_LATEST; main.cpp exports SFSEPlugin_Version itself.
    add_rules("commonlib.plugin")
    on_load(function(target)
        target:data_set("commonlib.plugin.config", {
            name = "SaySomethingStarfield",
            author = "Sonic1SVK",
            description = "Player-triggered short vanilla voice lines (Wwise external source) with native Gameplay Options"
        })
    end)
    add_deps("commonlibsf")
    add_packages("zlib")
    add_files("src/*.cpp")
    add_headerfiles("src/*.h")
