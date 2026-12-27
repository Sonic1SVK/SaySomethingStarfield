set_xmakever("3.0.0")
set_project("SaySomethingStarfield")
set_version("1.0.0")
set_arch("x64")
set_languages("c++23")
add_rules("mode.release")
includes("external/commonlibsf")
add_requires("zlib")

target("SaySomethingStarfield")
    add_rules("commonlibsf.plugin", {
        name = "SaySomethingStarfield",
        author = "SaySomethingStarfield",
        description = "Player-triggered short vanilla voice lines (Wwise external source) with native Gameplay Options"
    })
    add_packages("zlib")
    add_files("src/*.cpp")
    add_headerfiles("src/*.h")
