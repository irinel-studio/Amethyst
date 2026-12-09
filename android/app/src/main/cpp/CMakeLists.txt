cmake_minimum_required(VERSION 3.22.1)
project(amethyst LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(amethyst SHARED
    gb_core.cpp
    gba_core.cpp
    snes_core.cpp
    snes_ppu.cpp
    snes_apu.cpp
    sms_core.cpp
    audio_engine.cpp
    gl_renderer.cpp
    jni_bridge.cpp
)

target_compile_options(amethyst PRIVATE
    -O3
    -DNDEBUG
    -fno-exceptions
    -fno-rtti
    -fomit-frame-pointer
    -fvisibility=hidden
    -fno-math-errno
    -ffp-contract=fast
    -funroll-loops
    -flto
    -Wall
    -Wextra
)

target_link_options(amethyst PRIVATE
    -flto
    -Wl,--gc-sections
    -Wl,--exclude-libs,ALL
)

target_link_libraries(amethyst
    GLESv3
    aaudio
    android
    log
)
