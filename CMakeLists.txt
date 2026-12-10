cmake_minimum_required(VERSION 3.24)
project(mahjong_tactics VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MINGW OR CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic -finput-charset=UTF-8 -fexec-charset=UTF-8)
elseif(MSVC)
    add_compile_options(/W4 /utf-8)
endif()

add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)

# ------------------------------------------------------------------------------
# Third-party: nlohmann/json (header-only)
# ------------------------------------------------------------------------------
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

# ------------------------------------------------------------------------------
# Target 1: mt_core (Pure C++20 domain engine: zero UI / zero network / zero OS)
# ------------------------------------------------------------------------------
add_library(mt_core STATIC
    src/core/tile.cpp
    src/core/shanten.cpp
    src/core/ukeire.cpp
    src/core/shape_classifier.cpp
    src/core/sichuan_scoring.cpp
    src/core/situation.cpp
    src/core/sichuan_ruleset.cpp
    src/core/general_ruleset.cpp
    src/core/scenario_generator.cpp
)
target_include_directories(mt_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# ------------------------------------------------------------------------------
# Target 2: mt_sync (Memory decks, SM-2 SRS scheduler, remote sync contract)
# ------------------------------------------------------------------------------
add_library(mt_sync STATIC
    src/sync/srs_scheduler.cpp
    src/sync/deck_repository.cpp
    src/sync/puzzle_repository.cpp
    src/sync/sync_client.cpp
)
target_link_libraries(mt_sync PUBLIC mt_core nlohmann_json)

# ------------------------------------------------------------------------------
# Target 3: mt_coach (3-tier KnowledgeBase, NoteTableVerifier, Offline & AI Coach)
# ------------------------------------------------------------------------------
add_library(mt_coach STATIC
    src/coach/beginner_course.cpp
    src/coach/knowledge_base.cpp
    src/coach/offline_coach.cpp
    src/coach/prompt_builder.cpp
    src/coach/ai_coach.cpp
)
target_link_libraries(mt_coach PUBLIC mt_core nlohmann_json)
if(WIN32)
    target_link_libraries(mt_coach PRIVATE winhttp)
endif()

# ------------------------------------------------------------------------------
# Target 4: mt_app (Config & AppController coordinator)
# ------------------------------------------------------------------------------
add_library(mt_app STATIC
    src/app/config.cpp
    src/app/app_controller.cpp
)
target_link_libraries(mt_app PUBLIC mt_core mt_sync mt_coach nlohmann_json)

# ------------------------------------------------------------------------------
# Target 6: mt_tests (Automated CTest verification suite)
# ------------------------------------------------------------------------------
enable_testing()
add_executable(mt_tests
    tests/test_main.cpp
    tests/test_shanten_ukeire.cpp
    tests/test_shapes_and_notes.cpp
    tests/test_situation_defense.cpp
    tests/test_coach_and_srs.cpp
    tests/test_puzzle_bank.cpp
    tests/test_sync_and_rules.cpp
)
target_link_libraries(mt_tests PRIVATE mt_app)
target_compile_definitions(mt_tests PRIVATE
    MT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
if(MINGW)
    target_link_options(mt_tests PRIVATE -static-libgcc -static-libstdc++)
endif()

add_test(NAME mt_unit_tests COMMAND mt_tests)
