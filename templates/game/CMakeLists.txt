# A game made with the Phantom engine. Copy this folder to start a game of
# your own, rename the project and the program, and build it against an
# installed kit:
#
#     cmake -S . -B build -D CMAKE_PREFIX_PATH=<folder of the kit>
#     cmake --build build
#     cd data/.. && build/myGame
#
# The program runs from this folder, where it finds its data in data.
cmake_minimum_required(VERSION 3.25)
project(MyGame VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(Phantom 0.2 CONFIG REQUIRED)

phantomAddGame(myGame main.c simulation/regeneration.c)
target_include_directories(myGame PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

# The game's simulation code must stay free of floating point, so every
# machine plays the same game; this test checks the folder of that code.
enable_testing()
phantomCheckDeterminism(myGameDeterminism "${CMAKE_CURRENT_SOURCE_DIR}/simulation")
