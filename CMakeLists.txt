# Mega Man 2 (USA) on the NESRecomp cycle backend.
#
#   cmake -S . -B build-play -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-play --parallel
#   ./build-play/mm2recomp megaman2.nes
#
# Your own ROM: megaman2.nes beside this file, or -DMM2_ROM=/path/to/rom.nes.
# Headless (logs, harvesting): add -DNESRECOMP_HEADLESS=ON, separate build dir.
cmake_minimum_required(VERSION 3.20)
project(MegaMan2Recomp C)

# The engine: a nesrecomp submodule here, else the shared fixed fork.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/nesrecomp/runner/cyc/project.cmake")
    set(_mm2_engine "${CMAKE_CURRENT_SOURCE_DIR}/nesrecomp")
else()
    set(_mm2_engine "$ENV{HOME}/Projects/nesrecomp")
endif()
set(NESRECOMP_ROOT "${_mm2_engine}" CACHE PATH "nesrecomp engine checkout")
if(NOT EXISTS "${NESRECOMP_ROOT}/runner/cyc/project.cmake")
    message(FATAL_ERROR "NESRECOMP_ROOT=${NESRECOMP_ROOT} is not a nesrecomp checkout")
endif()

# The launcher and in-game menu (recomp-ui): a submodule here, else the copy
# in DD2Recomp (pinned at the tested commit there).
if(NOT DEFINED CACHE{NESRECOMP_RECOMP_UI}
   AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/recomp_ui.cmake"
   AND EXISTS "$ENV{HOME}/Projects/DD2Recomp/recomp-ui/recomp_ui.cmake")
    set(NESRECOMP_RECOMP_UI "$ENV{HOME}/Projects/DD2Recomp/recomp-ui" CACHE STRING
        "recomp-ui checkout for the cycle host's launcher and menu")
endif()

set(MM2_ROM "${CMAKE_CURRENT_SOURCE_DIR}/megaman2.nes" CACHE FILEPATH "Mega Man 2 (USA) ROM")
if(NOT EXISTS "${MM2_ROM}")
    message(FATAL_ERROR "No ROM at ${MM2_ROM}: put your Mega Man 2 (USA) dump there as megaman2.nes, "
                        "or pass -DMM2_ROM=/path/to/rom.nes")
endif()
option(NESRECOMP_HEADLESS "Build without SDL window/audio support" OFF)

# Rewind starts off: its snapshot every few frames slows the frame after it,
# which breaks the even 120/180/240 pictures a second (players can turn it
# on in config.ini [Rewind] Enabled = 1).
add_compile_definitions(NESRECOMP_REWIND_DEFAULT=0)

include("${NESRECOMP_ROOT}/runner/cyc/project.cmake")

set(mm2_options "")
if(NESRECOMP_HEADLESS)
    list(APPEND mm2_options HEADLESS)
endif()

# seeds.txt: ROM code addresses to compile (no game data, safe to commit).
# capture.txt: code the game copies into RAM (holds game bytes, local only).
set(mm2_capture "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/capture.txt")
    set(mm2_capture CAPTURE_FILE "capture.txt")
endif()
nesrecomp_add_cycle_game(mm2recomp
    ROM          "${MM2_ROM}"
    GAME_CONFIG  "game.toml"
    SEED_FILE    "seeds.txt"
    ${mm2_capture}
    PLAYERS 1
    REGION NTSC
    HOST_EXTRAS  "src/mm2_extras.c"
    # A one-line note beside the program for your current password (shown and
    # edited in the launcher). It does not enter it into the game.
    PASSWORD_SAVE "megaman2_password.txt"
    ${mm2_options})

if(UNIX)
    target_link_libraries(mm2recomp PRIVATE m)
endif()
