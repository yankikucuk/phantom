# Builds ENet, the reliable and ordered UDP transport of multiplayer games,
# from its upstream sources. The upstream build checks which socket
# functions the system offers; Phantom's platforms are known, so the answers
# are written here instead: every Unix that Phantom builds for has them,
# and on Windows win32.c uses Winsock without asking.

add_library(enet STATIC
    callbacks.c
    compress.c
    host.c
    list.c
    packet.c
    peer.c
    protocol.c
    unix.c
    win32.c)
target_include_directories(enet SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(WIN32)
    target_link_libraries(enet PUBLIC ws2_32 winmm)
else()
    target_compile_definitions(enet PRIVATE
        HAS_FCNTL=1 HAS_POLL=1 HAS_GETADDRINFO=1 HAS_GETNAMEINFO=1 HAS_INET_PTON=1
        HAS_INET_NTOP=1 HAS_MSGHDR_FLAGS=1 HAS_SOCKLEN_T=1)
endif()

# ENet marks the fragments of a large packet with 1 << (number % 32), an
# int shifted into its sign bit, which UndefinedBehaviorSanitizer stops at
# once a saved game is sent to a joining player. The shift does what ENet
# means on every compiler Phantom uses, and the copy stays unchanged, so
# only that one check is left out of ENet in the sanitizing builds.
if(CMAKE_C_FLAGS MATCHES "undefined")
    target_compile_options(enet PRIVATE -fno-sanitize=shift)
endif()
