cmake_minimum_required(VERSION 3.16)
project(one_core VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Sources — Portable C++17 brain + stable C11 ABI
set(ONE_CORE_SOURCES
    src/sensor_filter.cpp
    src/target_tracker.cpp
    src/adaptive_learner.cpp
    src/sequence_engine.cpp
    src/safety_controller.cpp
    src/capsule.cpp
    src/protocol.cpp
    src/one_core_brain.cpp
    src/one_core_c_api.cpp
)

# Target — Static library (embed directly in C/C++ apps on Linux, Windows, Android NDK)
add_library(one_core_static STATIC ${ONE_CORE_SOURCES})
target_include_directories(one_core_static PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(one_core_static PUBLIC ONECORE_STATIC=1)

# Target — Shared library (libone_core.so on Linux, one_core.dll on Windows for ctypes/PInvoke/JNI)
add_library(one_core_shared SHARED ${ONE_CORE_SOURCES})
target_include_directories(one_core_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(one_core_shared PRIVATE ONECORE_BUILDING_DLL=1)
set_target_properties(one_core_shared PROPERTIES
    OUTPUT_NAME "one_core"
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)

if (MSVC)
    target_compile_options(one_core_static PRIVATE /W4 /D_CRT_SECURE_NO_WARNINGS)
    target_compile_options(one_core_shared PRIVATE /W4 /D_CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(one_core_static PRIVATE -Wall -Wextra -fPIC)
    target_compile_options(one_core_shared PRIVATE -Wall -Wextra)
endif()

# Target — Cross-platform Desktop Host Node (Linux POSIX sockets / Windows Winsock2)
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../desktop/one_core_node.cpp")
    add_executable(one_core_node ../desktop/one_core_node.cpp)
    target_link_libraries(one_core_node PRIVATE one_core_static)
    if (WIN32)
        target_link_libraries(one_core_node PRIVATE ws2_32)
    endif()
    if (MSVC)
        target_compile_options(one_core_node PRIVATE /W4 /D_CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(one_core_node PRIVATE -Wall -Wextra)
    endif()
endif()

# Tests — Portable CTest verification of C ABI, Welford learning, incubation, and capsule transfer
enable_testing()
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_core_portable.cpp")
    add_executable(test_core_portable tests/test_core_portable.cpp)
    target_link_libraries(test_core_portable PRIVATE one_core_static)
    if (MSVC)
        target_compile_options(test_core_portable PRIVATE /W4 /D_CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(test_core_portable PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME one_core_portable_tests COMMAND test_core_portable)
endif()
