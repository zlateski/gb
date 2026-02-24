cmake_minimum_required(VERSION 3.16)

project(Emulate LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(ENABLE_ROM_TESTS "Enable external blargg/mooneye regression runner in CTest" ON)

add_library(
    gbcore
    src/gb/apu.cpp
    src/gb/timer.cpp
    src/gb/ppu.cpp
    src/gb/cartridge.cpp
    src/gb/mmu.cpp
    src/gb/cpu.cpp
    src/gb/emulator.cpp
)

target_include_directories(gbcore PUBLIC include)

add_executable(emulate src/main.cpp)
target_link_libraries(emulate PRIVATE gbcore)

# ── Player with SDL2 + ASCII renderers ──────────────────────────────────────
find_package(SDL2 QUIET)

add_executable(emulate_play src/play.cpp)
target_link_libraries(emulate_play PRIVATE gbcore)

# ncurses for terminal renderer
find_package(Curses REQUIRED)
target_include_directories(emulate_play PRIVATE ${CURSES_INCLUDE_DIRS})
target_link_libraries(emulate_play PRIVATE ${CURSES_LIBRARIES})

if(SDL2_FOUND)
    target_include_directories(emulate_play PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(emulate_play PRIVATE ${SDL2_LIBRARIES})
else()
    # Try pkg-config as fallback (Homebrew on macOS)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(SDL2 QUIET sdl2)
    endif()
    if(SDL2_FOUND)
        target_include_directories(emulate_play PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_directories(emulate_play PRIVATE ${SDL2_LIBRARY_DIRS})
        target_link_libraries(emulate_play PRIVATE ${SDL2_LIBRARIES})
    else()
        message(WARNING "SDL2 not found – building emulate_play with ASCII renderer only")
        target_compile_definitions(emulate_play PRIVATE NO_SDL)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(emulate_tests tests/emulator_tests.cpp)
    target_link_libraries(emulate_tests PRIVATE gbcore)
    add_test(NAME emulator_unit_tests COMMAND emulate_tests)

    if(ENABLE_ROM_TESTS)
        # ── Download pre-built Mooneye test ROMs ────────────────────────────
        set(MOONEYE_BUILD "mts-20240926-1737-443f6e1")
        set(MOONEYE_URL "https://gekkio.fi/files/mooneye-test-suite/${MOONEYE_BUILD}/${MOONEYE_BUILD}.tar.gz")
        set(MOONEYE_BUILT_DIR "${CMAKE_SOURCE_DIR}/roms/mooneye-built")
        set(MOONEYE_STAMP "${MOONEYE_BUILT_DIR}/${MOONEYE_BUILD}/.downloaded")

        if(NOT EXISTS "${MOONEYE_STAMP}")
            message(STATUS "Downloading Mooneye pre-built ROMs: ${MOONEYE_BUILD}")
            file(DOWNLOAD "${MOONEYE_URL}" "${MOONEYE_BUILT_DIR}/${MOONEYE_BUILD}.tar.gz"
                 STATUS dl_status
                 SHOW_PROGRESS)
            list(GET dl_status 0 dl_code)
            if(dl_code EQUAL 0)
                execute_process(
                    COMMAND ${CMAKE_COMMAND} -E tar xzf "${MOONEYE_BUILT_DIR}/${MOONEYE_BUILD}.tar.gz"
                    WORKING_DIRECTORY "${MOONEYE_BUILT_DIR}")
                file(REMOVE "${MOONEYE_BUILT_DIR}/${MOONEYE_BUILD}.tar.gz")
                file(WRITE "${MOONEYE_STAMP}" "downloaded")
            else()
                message(WARNING "Failed to download Mooneye ROMs (status ${dl_code})")
            endif()
        endif()

        # ── Blargg ROMs come from the gb-test-roms submodule ────────────────
        set(BLARGG_ROM_DIR "${CMAKE_SOURCE_DIR}/roms/gb-test-roms")
        set(MOONEYE_ROM_DIR "${MOONEYE_BUILT_DIR}/${MOONEYE_BUILD}")

        add_executable(rom_regression tests/rom_regression.cpp)
        target_link_libraries(rom_regression PRIVATE gbcore)
        add_test(NAME rom_regression COMMAND rom_regression)
        set_tests_properties(rom_regression PROPERTIES
            ENVIRONMENT "BLARGG_ROM_DIR=${BLARGG_ROM_DIR};MOONEYE_ROM_DIR=${MOONEYE_ROM_DIR}")
    endif()
endif()
