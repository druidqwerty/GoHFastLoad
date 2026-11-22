cmake_minimum_required(VERSION 3.20)
project(goh_fast_load LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Static MSVC runtime (/MT) so VERSION.dll has zero external VC++ redist dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Third-party: MinHook (static)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/minhook)
if(TARGET minhook AND MSVC)
    target_compile_options(minhook PRIVATE /W0)
endif()

# Standalone cheat-free Fast-Load Cache proxy: VERSION.dll
add_library(VERSION SHARED
    src/version_proxy.cpp
    src/logger.cpp
    src/seh_mem.c
    src/fast_load.cpp
    src/dllmain.cpp
)
set_target_properties(VERSION PROPERTIES
    PREFIX ""
    OUTPUT_NAME "VERSION"
    SUFFIX ".dll"
)
target_include_directories(VERSION PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(VERSION PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(VERSION PRIVATE /W4 /WX /utf-8)
endif()
target_link_libraries(VERSION PRIVATE
    minhook
)

# Offline unit test: test_version_proxy.exe
add_executable(test_version_proxy
    tests/test_version_proxy.cpp
    src/logger.cpp
)
target_include_directories(test_version_proxy PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(test_version_proxy PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(test_version_proxy PRIVATE /W4 /WX /utf-8)
endif()
