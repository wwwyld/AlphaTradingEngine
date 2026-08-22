cmake_minimum_required(VERSION 3.16)
project(AlphaTradingEngine VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)
set(CMAKE_CXX_FLAGS_DEBUG "-g -O0")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

# Core library
file(GLOB_RECURSE LIB_SOURCES CONFIGURE_DEPENDS "src/*.cpp")
add_library(alpha_trading_core STATIC ${LIB_SOURCES})
target_include_directories(alpha_trading_core PUBLIC include)
target_link_libraries(alpha_trading_core
    PUBLIC
        CURL::libcurl
        OpenSSL::SSL
        OpenSSL::Crypto
        Threads::Threads
)

# Main executable
add_executable(alpha_trading_engine app/main.cpp)
target_link_libraries(alpha_trading_engine PRIVATE alpha_trading_core)

# Tests
enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE alpha_trading_core)
add_test(NAME core_tests COMMAND core_tests)
