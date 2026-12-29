set_xmakever("3.0.0")
set_project("SaySomethingStarfield")
set_version("1.4.0")
set_arch("x64")
set_languages("c++23")
add_rules("mode.release")
includes("external/commonlibsf")
add_requires("zlib")

target("SaySomethingStarfield")
    add_rules("commonlibsf.plugin", {
        name = "SaySomethingStarfield",
        author = "Sonic1SVK",
        description = "Player-triggered short vanilla voice lines (Wwise external source) with native Gameplay Options"
    })
    -- Starfield runtime target. CommonLibSF's generated SFSEPlugin_Version uses
    -- SFSE::RUNTIME_LATEST (1.16.244.0 at the pinned CommonLibSF commit);
    -- main.cpp static_asserts that it matches these values.
    add_defines(
        "SSF_TARGET_RUNTIME_VERSION_MAJOR=1",
        "SSF_TARGET_RUNTIME_VERSION_MINOR=16",
        "SSF_TARGET_RUNTIME_VERSION_PATCH=244",
        "SSF_TARGET_RUNTIME_VERSION_BUILD=0"
    )
    add_packages("zlib")
    add_files("src/*.cpp")
    add_headerfiles("src/*.h")
