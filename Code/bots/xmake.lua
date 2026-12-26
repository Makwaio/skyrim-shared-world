
-- Fake players for the server (never shipped): TPBots 127.0.0.1:10601 6 300
target("TPBots")
    set_kind("binary")
    set_group("Tests")
    add_includedirs(".", "../encoding", "../../Libraries/")
    add_files("*.cpp")
    add_deps("SkyrimEncoding", "CommonLib", "TiltedConnect")
    add_packages(
        "gamenetworkingsockets",
        "tiltedcore",
        "hopscotch-map",
        "mimalloc",
        "glm")