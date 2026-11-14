# Builds nestegg, the WebM demuxer of Mozilla, which reads the packets of
# the pictures and the sound from the container of cinematic videos.

add_library(nestegg STATIC src/nestegg.c)
target_include_directories(nestegg SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
