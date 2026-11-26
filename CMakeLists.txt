cmake_minimum_required(VERSION 3.20)
project(goh_fast_load LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Static MSVC runtime (/MT) so VERSION.dll has zero external VC++ redist dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Third-party: MinHook (static) — reuse parent's target if embedded via add_subdirectory
if(NOT TARGET minhook)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/minhook)
    if(TARGET minhook AND MSVC)
        target_compile_options(minhook PRIVATE /W0)
    endif()
endif()

# Third-party: libdeflate v1.23 (static, SIMD BMI2/AVX2/VPCLMULQDQ decompressor + CRC32)
if(NOT TARGET libdeflate_static)
    set(LIBDEFLATE_BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)
    set(LIBDEFLATE_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
    set(LIBDEFLATE_COMPRESSION_SUPPORT OFF CACHE BOOL "" FORCE)
    set(LIBDEFLATE_DECOMPRESSION_SUPPORT ON CACHE BOOL "" FORCE)
    set(LIBDEFLATE_ZLIB_SUPPORT OFF CACHE BOOL "" FORCE)
    set(LIBDEFLATE_GZIP_SUPPORT ON CACHE BOOL "" FORCE)
    set(LIBDEFLATE_BUILD_GZIP OFF CACHE BOOL "" FORCE)
    set(LIBDEFLATE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(LIBDEFLATE_USE_SHARED_LIB OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/libdeflate)
    if(TARGET libdeflate_static AND MSVC)
        target_compile_options(libdeflate_static PRIVATE /W0)
    endif()
endif()

# Reusable static core library (linkable both by standalone VERSION.dll and host DLLs)
add_library(goh_fast_load_core STATIC
    src/seh_mem.c
    src/sdl_lexer_fast.cpp
    src/fast_load.cpp
)
target_include_directories(goh_fast_load_core
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_definitions(goh_fast_load_core PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
if(MSVC)
    target_compile_options(goh_fast_load_core PRIVATE /W4 /WX /utf-8)
endif()
target_link_libraries(goh_fast_load_core PRIVATE minhook libdeflate_static)

# Standalone targets built only when goh-fast-load is the root CMake project
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_library(VERSION SHARED
        src/version_proxy.cpp
        src/logger.cpp
        src/dllmain.cpp
    )
    set_target_properties(VERSION PROPERTIES
        PREFIX ""
        OUTPUT_NAME "VERSION"
        SUFFIX ".dll"
    )
    target_include_directories(VERSION PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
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
        goh_fast_load_core
    )

    # Offline unit test 1: test_version_proxy.exe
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

    # Offline unit test 2: test_fast_load_core.exe (DFA equivalence, Murmur2, ASCII fast-paths, MacroSub, ZIP64 mmap)
    add_executable(test_fast_load_core
        tests/test_fast_load_core.cpp
        src/sdl_lexer_fast.cpp
        src/seh_mem.c
    )
    target_include_directories(test_fast_load_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(test_fast_load_core PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
    )
    if(MSVC)
        target_compile_options(test_fast_load_core PRIVATE /W4 /WX /utf-8)
    endif()
    target_link_libraries(test_fast_load_core PRIVATE libdeflate_static)
endif()
