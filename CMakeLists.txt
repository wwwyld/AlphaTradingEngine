cmake_minimum_required(VERSION 3.16)
project(BinanceTrader)

set(CMAKE_CXX_STANDARD 17)

# 包含头文件路径
include_directories(include)

# 源文件
file(GLOB_RECURSE SOURCES "src/*.cpp")

add_executable(binance_trader app/main.cpp ${SOURCES})

# 链接库
find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)

target_link_libraries(binance_trader PRIVATE CURL::libcurl OpenSSL::SSL OpenSSL::Crypto pthread)
