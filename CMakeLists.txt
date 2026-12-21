cmake_minimum_required(VERSION 3.16)
project(ChessCPP VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CHESS_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(CHESS_BUILD_TESTS "Build unit and perft tests" ON)

add_library(chess_core STATIC
    src/zobrist.cpp
    src/bitboard.cpp
    src/position.cpp
    src/eval.cpp
    src/search.cpp
    src/uci.cpp
    src/cli.cpp
)

target_include_directories(chess_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(chess_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(chess_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CHESS_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(chess_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(chess_core PUBLIC -fsanitize=address,undefined)
endif()

add_executable(chess src/main.cpp)
target_link_libraries(chess PRIVATE chess_core)
if(MSVC)
    target_compile_options(chess PRIVATE /W4 /permissive-)
else()
    target_compile_options(chess PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CHESS_BUILD_TESTS)
    enable_testing()
    add_executable(chess_tests tests/test_main.cpp)
    target_link_libraries(chess_tests PRIVATE chess_core)
    if(MSVC)
        target_compile_options(chess_tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(chess_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME chess_unit_and_perft COMMAND chess_tests)
endif()
