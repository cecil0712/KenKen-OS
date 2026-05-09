cmake_minimum_required(VERSION 3.10)
project(KenKen)

find_package(Curses REQUIRED)
include_directories(${CURSES_INCLUDE_DIR})

add_executable(kenken_client
        kenken_client.c
        kenken_logic.c
        kenken_network.c
        kenken_storage.c
)
target_link_libraries(kenken_client ${CURSES_LIBRARIES})

add_executable(kenken_server
        kenken_server.c
        kenken_logic.c
        kenken_network.c
        kenken_storage.c
)
target_link_libraries(kenken_server ${CURSES_LIBRARIES})