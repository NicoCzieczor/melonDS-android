# PokéHub Emu – eigenes Modul (Teil des melonDS-Forks, GPL-3.0)
#
# core/     reines C++17 ohne melonDS und Qt → später 1:1 in der Android-App nutzbar und ohne Emulator testbar
# desktop/  Andockstellen an das Qt-Frontend (Menü, Fenster, Hook nach RunFrame) – eingebunden über
#           desktop/desktop.cmake aus src/frontend/qt_sdl/CMakeLists.txt (muss dort laufen, siehe Kommentar dort)

add_library(nuzlocke_core STATIC
    core/battle.cpp
    core/catch_calc.cpp
    core/damage_calc.cpp
    core/duo_client.cpp
    core/duo_host.cpp
    core/duo_state.cpp
    core/encounters.cpp
    core/game_b2w2.cpp
    core/game_data.cpp
    core/game_module.cpp
    core/game_oras.cpp
    core/game_platinum.cpp
    core/games.cpp
    core/hub_views.cpp
    core/locator.cpp
    core/log.cpp
    core/nds_rom.cpp
    core/pk4.cpp
    core/pokedex.cpp
    core/ram3ds.cpp
    core/recorder.cpp
    core/rom_data.cpp
    core/run_state.cpp
    core/save_block.cpp
    core/save_b2w2.cpp
    core/save_oras.cpp
    core/session.cpp
    core/soul_link.cpp
    core/tracker.cpp
    core/type_calc.cpp
)
# Includes immer mit Pfad: #include "nuzlocke/core/log.h"
target_include_directories(nuzlocke_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(nuzlocke_core PUBLIC cxx_std_17)
# Session hat einen eigenen Hintergrund-Thread (std::thread)
find_package(Threads REQUIRED)
target_link_libraries(nuzlocke_core PUBLIC Threads::Threads)
if (MSVC)
    target_compile_options(nuzlocke_core PRIVATE /utf-8)
endif()

# Prüfwerkzeug ohne Oberfläche (rechnet mit nuzlocke-core, Vergleich mit dem Hub per tools/pokehub/check-*.mjs).
# Nur hier im Desktop-Fork: Android und Azahar bekommen eine Kopie ohne tools/ (scripts/sync-core-*.sh).
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/nuzlocke_check.cpp")
    add_executable(nuzlocke_check tools/nuzlocke_check.cpp tools/duo_client_test.cpp tools/duo_pipe.cpp
                                  tools/live5_test.cpp tools/scan6.cpp tools/live6_test.cpp)
    target_link_libraries(nuzlocke_check PRIVATE nuzlocke_core)
endif()
