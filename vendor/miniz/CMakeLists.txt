# Builds miniz, which reads and writes the zip packages of maps (.phx) with
# deflate compression, from its single upstream source file. The parts that
# Phantom does not use stay in the file but are switched off.

add_library(miniz STATIC miniz.c)
target_include_directories(miniz SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(miniz PUBLIC MINIZ_NO_TIME)
