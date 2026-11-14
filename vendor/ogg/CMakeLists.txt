# Builds libogg, which reads and writes the pages of Ogg streams. Its
# configure step only fills in config_types.h with the fixed-width types,
# so include/ogg/config_types.h, which belongs to Phantom, takes them from
# stdint.h.

add_library(ogg STATIC src/bitwise.c src/framing.c)
target_include_directories(ogg SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
