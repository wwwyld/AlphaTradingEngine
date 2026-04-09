cmake_minimum_required(VERSION 3.16)
project(BinanceTrader)

set(CMAKE_CXX_STANDARD 17)

include_directories(include)

file(GLOB_RECURSE SOURCES "src/*.cpp")

add_executable(binance_trader app/main.cpp ${SOURCES})

target_include_directories(binance_trader PRIVATE include)

target_link_libraries(binance_trader PRIVATE curl ssl crypto pthread)
