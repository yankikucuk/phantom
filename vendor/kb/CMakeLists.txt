# Builds the text shaper kb_text_shape from its single upstream header.
# The header holds the whole library, and textShape.c, which belongs to
# Phantom, compiles its implementation once. The library is built without
# Phantom's warning policy, like the other vendored code.

add_library(kbTextShape STATIC textShape.c)
target_include_directories(kbTextShape SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
