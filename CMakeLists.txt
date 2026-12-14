cmake_minimum_required(VERSION 3.24)
project(mahjong_tactics VERSION 0.1.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    set(CMAKE_OBJCXX_EXTENSIONS OFF)
endif()

if(MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(-Wall -Wextra -Wpedantic -finput-charset=UTF-8 -fexec-charset=UTF-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(-Wall -Wextra $<$<COMPILE_LANGUAGE:CXX>:-Wpedantic>)
elseif(MSVC)
    add_compile_options(/W4 /utf-8)
endif()

if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

# ------------------------------------------------------------------------------
# Third-party: nlohmann/json (header-only)
# ------------------------------------------------------------------------------
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

# ------------------------------------------------------------------------------
# Third-party: Dear ImGui (Windows Win32+DX11 / Linux SDL2+OpenGL3)
# ------------------------------------------------------------------------------
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
set(IMGUI_CORE_SOURCES
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
)
if(WIN32)
    add_library(imgui_dx11 STATIC
        ${IMGUI_CORE_SOURCES}
        "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
    )
    target_include_directories(imgui_dx11 PUBLIC
        "${IMGUI_DIR}"
        "${IMGUI_DIR}/backends"
    )
    target_link_libraries(imgui_dx11 PUBLIC d3d11 dxgi d3dcompiler)
    if(MINGW OR CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(imgui_dx11 PRIVATE -Wno-unused-parameter -Wno-missing-field-initializers -Wno-pedantic)
    endif()
else()
    find_package(Threads REQUIRED)
    find_package(SDL2 REQUIRED)
    find_package(OpenGL REQUIRED)
    add_library(imgui_sdl2_gl3 STATIC
        ${IMGUI_CORE_SOURCES}
        "${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
    )
    target_include_directories(imgui_sdl2_gl3 PUBLIC
        "${IMGUI_DIR}"
        "${IMGUI_DIR}/backends"
    )
    target_link_libraries(imgui_sdl2_gl3 PUBLIC SDL2::SDL2 OpenGL::GL ${CMAKE_DL_LIBS})
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(imgui_sdl2_gl3 PRIVATE -Wno-unused-parameter -Wno-missing-field-initializers -Wno-pedantic)
    endif()
endif()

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
    src/core/ruleset_registry.cpp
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
    target_sources(mt_coach PRIVATE src/coach/ai_http_win32.cpp)
    target_link_libraries(mt_coach PRIVATE winhttp)
elseif(APPLE)
    find_package(Threads REQUIRED)
    target_sources(mt_coach PRIVATE src/coach/ai_http_apple.mm)
    set_source_files_properties(src/coach/ai_http_apple.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(mt_coach PRIVATE "-framework Foundation" Threads::Threads)
else()
    target_sources(mt_coach PRIVATE src/coach/ai_http_stub.cpp)
    target_link_libraries(mt_coach PRIVATE Threads::Threads)
endif()

# ------------------------------------------------------------------------------
# Target 4: mt_app (Config, AppController & cross-platform updater)
# ------------------------------------------------------------------------------
add_library(mt_app STATIC
    src/app/config.cpp
    src/app/app_controller.cpp
    src/app/updater.cpp
    src/app/updater_platform_common.cpp
)
target_link_libraries(mt_app PUBLIC mt_core mt_sync mt_coach nlohmann_json)
target_compile_definitions(mt_app PUBLIC
    MT_APP_VERSION="${PROJECT_VERSION}"
    MT_GITHUB_REPO="YicenLab/mahjong-tactics"
)
if(WIN32)
    target_sources(mt_app PRIVATE src/app/updater_win32.cpp)
    target_link_libraries(mt_app PRIVATE winhttp bcrypt)
else()
    target_sources(mt_app PRIVATE src/app/updater_posix.cpp)
    target_link_libraries(mt_app PRIVATE Threads::Threads)
endif()

# ------------------------------------------------------------------------------
# Target 5: mahjong_tactics (Cross-platform Dear ImGui GUI; Win32+DX11 / SDL2+GL3)
# ------------------------------------------------------------------------------
set(MT_UI_COMMON_SOURCES
    src/ui/theme.cpp
    src/ui/theme_fonts.cpp
    src/ui/theme_icons.cpp
    src/ui/file_dialog.cpp
    src/ui/touch_scroll.cpp
    src/ui/tile_renderer.cpp
    src/ui/lobby_view.cpp
    src/ui/beginner_course_blocks.cpp
    src/ui/beginner_course_view.cpp
    src/ui/puzzle_bank_view.cpp
    src/ui/table_layout.cpp
    src/ui/table_situation.cpp
    src/ui/table_drills.cpp
    src/ui/table_view.cpp
    src/ui/coach_drawer.cpp
    src/ui/settings_tabs.cpp
    src/ui/settings_overlay.cpp
    src/ui/memory_dojo_view.cpp
    src/ui/tools_views.cpp
)
if(WIN32)
    add_executable(mahjong_tactics WIN32
        src/ui/main.cpp
        ${MT_UI_COMMON_SOURCES}
    )
    target_link_libraries(mahjong_tactics PRIVATE mt_app imgui_dx11 dwmapi advapi32 ole32 uuid shell32)
else()
    add_executable(mahjong_tactics
        src/ui/main_linux.cpp
        ${MT_UI_COMMON_SOURCES}
    )
    target_link_libraries(mahjong_tactics PRIVATE mt_app imgui_sdl2_gl3)
endif()
if(MINGW)
    target_link_options(mahjong_tactics PRIVATE -municode -static-libgcc -static-libstdc++)
endif()

# Copy built-in data assets alongside executable for portable deployment
add_custom_command(TARGET mahjong_tactics POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/data"
        "$<TARGET_FILE_DIR:mahjong_tactics>/data"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config.example.json"
        "$<TARGET_FILE_DIR:mahjong_tactics>/config.example.json"
)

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
    tests/test_updater.cpp
)
target_link_libraries(mt_tests PRIVATE mt_app)
target_compile_definitions(mt_tests PRIVATE
    MT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
if(MINGW)
    target_link_options(mt_tests PRIVATE -static-libgcc -static-libstdc++)
endif()

add_test(NAME mt_unit_tests COMMAND mt_tests)

# Capture real hit rectangles without shipping test hooks or opening a graphics device.
add_library(imgui_headless STATIC ${IMGUI_CORE_SOURCES})
target_include_directories(imgui_headless PUBLIC "${IMGUI_DIR}")
target_compile_definitions(imgui_headless PUBLIC IMGUI_ENABLE_TEST_ENGINE)

add_executable(mt_ui_tests
    tests/test_main.cpp
    tests/test_ui_glyphs.cpp
    tests/test_beginner_course_view.cpp
    tests/test_mobile_adaptation.cpp
    ${MT_UI_COMMON_SOURCES}
)
target_include_directories(mt_ui_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(mt_ui_tests PRIVATE mt_app imgui_headless)
if(WIN32)
    target_link_libraries(mt_ui_tests PRIVATE ole32 uuid shell32)
endif()
target_compile_definitions(mt_ui_tests PRIVATE
    MT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)
if(MINGW)
    target_link_options(mt_ui_tests PRIVATE -static-libgcc -static-libstdc++)
endif()

add_test(NAME mt_ui_glyph_tests COMMAND mt_ui_tests)
