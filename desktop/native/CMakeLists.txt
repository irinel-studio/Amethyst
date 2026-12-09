cmake_minimum_required(VERSION 3.20)
project(amethyst_desktop LANGUAGES CXX)

# Biblioteca nativa da versão de PC (amethyst.dll no Windows).
# Os núcleos GB/GBC/GBA/SNES/SMS/GG são os mesmos do Android: o código fica em android/app/src/main/cpp.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../android/app/src/main/cpp)

# Só os cabeçalhos do JNI são necessários (jni.h vem com o JDK).
if(NOT DEFINED ENV{JAVA_HOME})
    message(FATAL_ERROR "Defina JAVA_HOME apontando para um JDK 17 ou mais novo.")
endif()
file(TO_CMAKE_PATH "$ENV{JAVA_HOME}" JDK_HOME)
if(WIN32)
    set(JNI_INCLUDE_DIRS ${JDK_HOME}/include ${JDK_HOME}/include/win32)
elseif(APPLE)
    set(JNI_INCLUDE_DIRS ${JDK_HOME}/include ${JDK_HOME}/include/darwin)
else()
    set(JNI_INCLUDE_DIRS ${JDK_HOME}/include ${JDK_HOME}/include/linux)
endif()

add_library(amethyst SHARED
    ${CORE_DIR}/gb_core.cpp
    ${CORE_DIR}/gba_core.cpp
    ${CORE_DIR}/snes_core.cpp
    ${CORE_DIR}/snes_ppu.cpp
    ${CORE_DIR}/snes_apu.cpp
    ${CORE_DIR}/sms_core.cpp
    ${CORE_DIR}/audio_engine.cpp
    desktop_bridge.cpp
)

target_include_directories(amethyst PRIVATE ${CORE_DIR} ${JNI_INCLUDE_DIRS})

target_compile_options(amethyst PRIVATE
    -O3
    -DNDEBUG
    -fno-rtti
    -fomit-frame-pointer
    -fno-math-errno
    -funroll-loops
    -Wall
)

if(WIN32)
    # Sem depender das DLLs do MinGW: tudo fica dentro da amethyst.dll.
    set_target_properties(amethyst PROPERTIES PREFIX "")
    target_link_options(amethyst PRIVATE -s -static -static-libgcc -static-libstdc++)
    target_link_libraries(amethyst PRIVATE winmm)
endif()
