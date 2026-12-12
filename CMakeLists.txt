cmake_minimum_required(VERSION 3.16)
project(AlphaTradingEngine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ALPHA_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ALPHA_ENABLE_WARNINGS "Enable strict compiler warnings" ON)

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

file(GLOB_RECURSE ALPHA_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

# This experimental strategy source currently depends on a missing header/type
# (research/PortfolioBacktestEngine.h). Keep it out of the build until that
# feature is repaired rather than making the supported targets unbuildable.
list(FILTER ALPHA_CORE_SOURCES EXCLUDE REGEX "/TrendPullbackBreakoutStrategy\\.cpp$")

add_library(alpha_core STATIC ${ALPHA_CORE_SOURCES})
target_include_directories(alpha_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(alpha_core
    PUBLIC
        CURL::libcurl
        OpenSSL::SSL
        OpenSSL::Crypto
        Threads::Threads
)

if(ALPHA_ENABLE_WARNINGS)
    if(MSVC)
        target_compile_options(alpha_core PRIVATE /W4 /permissive-)
    else()
        target_compile_options(alpha_core PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(ALPHA_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(alpha_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(alpha_core PUBLIC -fsanitize=address,undefined)
endif()

add_executable(binance_trader app/main.cpp)
target_link_libraries(binance_trader PRIVATE alpha_core)

include(CTest)
if(BUILD_TESTING)
    function(alpha_add_test target source)
        add_executable(${target} ${source})
        target_link_libraries(${target} PRIVATE alpha_core)
        # Keep assert-based checks active even when the overall build is Release.
        if(MSVC)
            target_compile_options(${target} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${target} PRIVATE -UNDEBUG)
        endif()
        add_test(NAME ${target} COMMAND ${target})
        set_tests_properties(${target} PROPERTIES LABELS "unit")
    endfunction()

    alpha_add_test(core_tests tests/core_tests.cpp)
    alpha_add_test(ai_foundation_tests tests/ai_foundation_tests.cpp)
    alpha_add_test(account_tests tests/account_tests.cpp)
    alpha_add_test(execution_tests tests/execution_tests.cpp)
endif()

install(TARGETS binance_trader RUNTIME DESTINATION bin)
