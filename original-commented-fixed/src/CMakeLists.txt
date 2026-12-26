cmake_minimum_required(VERSION 3.10.0)
project(bin2sym VERSION 0.1.0 LANGUAGES C)

add_executable(bin2sym bin2sym.c rd_sl.c)
target_include_directories(bin2sym PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(bin2sym PRIVATE m)

add_executable(flt2wav flt2wav.c)
target_include_directories(flt2wav PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(flt2wav PRIVATE m)

add_executable(modpm modpm.c filter.c)
target_include_directories(modpm PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(modpm PRIVATE m)

add_executable(wav2bin wav2bin.c decode.c filter.c fft.c rd_sl.c)
target_include_directories(wav2bin PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(wav2bin PRIVATE m)