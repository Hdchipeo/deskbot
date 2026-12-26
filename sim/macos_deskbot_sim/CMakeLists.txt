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
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_wifi_ui" "${CMAKE_BINARY_DIR}/deskbot_wifi_ui")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../components/deskbot_imu" "${CMAKE_BINARY_DIR}/deskbot_imu")

# Locate SDL2 (Homebrew on Apple Silicon / Intel macOS)
find_package(SDL2 REQUIRED)
find_path(DESKBOT_FFMPEG_INCLUDE libavformat/avformat.h HINTS /opt/homebrew/opt/ffmpeg/include /usr/local/opt/ffmpeg/include REQUIRED)
foreach(codec_lib avformat avcodec avutil swresample)
    find_library(DESKBOT_${codec_lib} NAMES ${codec_lib} HINTS /opt/homebrew/opt/ffmpeg/lib /usr/local/opt/ffmpeg/lib REQUIRED)
endforeach()

add_executable(deskbot_sim
    src/main.cpp
    src/round_display_bridge.cpp
    src/kinematic_view.cpp
    src/studio_panel.cpp
    src/sdl_audio_bridge.cpp
    src/sd_voice_audio.cpp
    src/sdl_music_input.cpp
    src/sd_bundle_media.cpp
)

target_include_directories(deskbot_sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${DESKBOT_FFMPEG_INCLUDE}"
)

target_link_libraries(deskbot_sim PRIVATE
    deskbot_scenarios
    deskbot_music
    deskbot_audio
    deskbot_motion
    deskbot_wifi_ui
    deskbot_imu
    SDL2::SDL2
    ${DESKBOT_avformat} ${DESKBOT_avcodec} ${DESKBOT_avutil} ${DESKBOT_swresample}
)

target_compile_options(deskbot_sim PRIVATE
    -Wall -Wextra -Wpedantic
)
target_compile_definitions(deskbot_sim PRIVATE
    DESKBOT_DEFAULT_SD_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../../scenarios/dist/library50_voice_v5"
)

# Keep the CLI binary for deterministic gates, and a recognizable native app for
# macOS launch/automation. Both execute the exact same compiled code.
if(APPLE)
    set(DESKBOT_APP_CONTENTS "${CMAKE_BINARY_DIR}/Deskbot Studio.app/Contents")
    configure_file(Info.plist.in "${DESKBOT_APP_CONTENTS}/Info.plist" COPYONLY)
    add_custom_command(TARGET deskbot_sim POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${DESKBOT_APP_CONTENTS}/MacOS"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:deskbot_sim> "${DESKBOT_APP_CONTENTS}/MacOS/deskbot_sim"
    )
endif()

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

add_executable(deskbot_servo_test src/deskbot_servo_test.cpp)
target_link_libraries(deskbot_servo_test PRIVATE deskbot_scenarios deskbot_motion)
target_compile_options(deskbot_servo_test PRIVATE -Wall -Wextra -Wpedantic)

add_executable(deskbot_voice_test src/deskbot_voice_test.cpp src/sd_voice_audio.cpp src/round_display_bridge.cpp)
target_include_directories(deskbot_voice_test PRIVATE src "${DESKBOT_FFMPEG_INCLUDE}")
target_link_libraries(deskbot_voice_test PRIVATE deskbot_scenarios deskbot_motion SDL2::SDL2 ${DESKBOT_avformat} ${DESKBOT_avcodec} ${DESKBOT_avutil} ${DESKBOT_swresample})
target_compile_options(deskbot_voice_test PRIVATE -Wall -Wextra -Wpedantic)

add_executable(deskbot_autoplay_test src/deskbot_autoplay_test.cpp)
target_link_libraries(deskbot_autoplay_test PRIVATE deskbot_scenarios)
target_compile_options(deskbot_autoplay_test PRIVATE -Wall -Wextra -Wpedantic)

add_executable(deskbot_graphics_v2_test src/deskbot_graphics_v2_test.cpp)
target_link_libraries(deskbot_graphics_v2_test PRIVATE deskbot_scenarios deskbot_eyes lvgl)
target_compile_options(deskbot_graphics_v2_test PRIVATE -Wall -Wextra -Wpedantic)
