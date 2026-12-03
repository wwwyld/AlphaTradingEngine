cmake_minimum_required(VERSION 3.16)
project(CryptoRecoveryLab VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

add_executable(crypto_recovery_lab src/main.cpp)
target_link_libraries(crypto_recovery_lab PRIVATE OpenSSL::Crypto Threads::Threads)
target_compile_definitions(crypto_recovery_lab PRIVATE BIP39_WORDLIST_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/english.txt")
target_compile_options(crypto_recovery_lab PRIVATE -Wall -Wextra -Wpedantic)

enable_testing()
add_test(NAME recovery_lab_self_test COMMAND crypto_recovery_lab --self-test)
