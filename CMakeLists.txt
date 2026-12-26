add_subdirectory(cfec)

cmake_minimum_required(VERSION 3.10.0)
project(rdftx VERSION 0.1.0 LANGUAGES C)

add_executable(rdftx main.c wav.c modem.c tx.c filter.c rx.c sigutils.c frame_search.c lt_search.c decode.c)
target_link_libraries(rdftx cfec m)

