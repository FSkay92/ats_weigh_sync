cmake_minimum_required(VERSION 3.20)
project(ats_weigh_sync LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Se mover o SDK para C:\dev\ats_weigh_sync\sdk, troque CMAKE_CURRENT_SOURCE_DIR por "${CMAKE_CURRENT_SOURCE_DIR}/sdk"
set(TSPE_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH "Path to extracted TSPE SDK")

add_library(ats_weigh_sync SHARED
    src/plugin.cpp
    src/weigh_stations.h
    src/memory_scanner.h
)

target_include_directories(ats_weigh_sync PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${TSPE_SDK_DIR}/include"
    "${TSPE_SDK_DIR}/imgui"
)

# Se o CMakeLists original do SDK definir um alvo ou função própria para tspe_ui,
# confira o nome exato lá; caso contrário, ligue a .lib de importação de lib/ (x64):
set(TSPE_UI_LIB "${TSPE_SDK_DIR}/lib/tspe_ui.lib")
if(EXISTS "${TSPE_UI_LIB}")
    target_link_libraries(ats_weigh_sync PRIVATE "${TSPE_UI_LIB}")
else()
    message(FATAL_ERROR "Confira o nome exato da biblioteca em ${TSPE_SDK_DIR}/lib e ajuste TSPE_UI_LIB.")
endif()

# Garante que o nome da DLL bata com o id do plugin ("ats_weigh_sync.dll")
set_target_properties(ats_weigh_sync PROPERTIES
    OUTPUT_NAME "ats_weigh_sync"
)

if(MSVC)
    target_compile_options(ats_weigh_sync PRIVATE /W4 /permissive-)
    target_compile_definitions(ats_weigh_sync PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
endif()
