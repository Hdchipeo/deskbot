cmake_minimum_required(VERSION 3.16)
project(deskbot_macos_sim LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Configure LVGL v9.5.0 to use our simulator lv_conf.h and skip demos/examples
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/third_party/lvgl" "${CMAKE_BINARY_DIR}/lvgl")

# Shared portable firmware components (same code compiled on ESP32-S3)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_eyes" "${CMAKE_BINARY_DIR}/deskbot_eyes")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_motion" "${CMAKE_BINARY_DIR}/deskbot_motion")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_audio" "${CMAKE_BINARY_DIR}/deskbot_audio")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_music" "${CMAKE_BINARY_DIR}/deskbot_music")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_scenarios" "${CMAKE_BINARY_DIR}/deskbot_scenarios")

# Locate SDL2 (Homebrew on Apple Silicon / Intel macOS)
find_package(SDL2 REQUIRED)

add_executable(deskbot_sim
    src/main.cpp
    src/round_display_bridge.cpp
    src/kinematic_view.cpp
    src/studio_panel.cpp
    src/sdl_audio_bridge.cpp
    src/sdl_music_input.cpp
)

target_include_directories(deskbot_sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(deskbot_sim PRIVATE
    deskbot_scenarios
    deskbot_music
    deskbot_audio
    deskbot_motion
    lvgl
    SDL2::SDL2
)

target_compile_options(deskbot_sim PRIVATE
    -Wall -Wextra -Wpedantic
)

# Standalone deterministic DSP & Dance Engine verification executable
add_executable(deskbot_music_test
    src/deskbot_music_test.cpp
)
target_link_libraries(deskbot_music_test PRIVATE
    deskbot_music
    deskbot_motion
)
target_compile_options(deskbot_music_test PRIVATE
    -Wall -Wextra -Wpedantic
)

# Offline WAV + Built-in MEMS-Degraded Evaluation Harness (MIREX Acc1/Acc2, Beat F1, Meter, Genre, Stop)
add_executable(deskbot_music_eval
    src/deskbot_music_eval.cpp
)
target_link_libraries(deskbot_music_eval PRIVATE
    deskbot_music
)
target_compile_options(deskbot_music_eval PRIVATE
    -Wall -Wextra -Wpedantic
)

# Shared C ABI bridge so Python/MuJoCo can execute the exact same C++ MotionEngine standalone
add_library(deskbot_motion_c SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_motion/src/deskbot_motion_c.cpp"
)
target_link_libraries(deskbot_motion_c PRIVATE deskbot_motion)
target_compile_features(deskbot_motion_c PRIVATE cxx_std_17)
