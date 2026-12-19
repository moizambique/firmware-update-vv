cmake_minimum_required(VERSION 3.16)
project(firmware_update_vv CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FWU_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

add_compile_options(-Wall -Wextra -Wpedantic -Werror)
if(FWU_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Library: everything except the command-line simulator.
file(GLOB FWU_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
list(FILTER FWU_SOURCES EXCLUDE REGEX "bootsim_main\\.cpp$")
add_library(fwu_core STATIC ${FWU_SOURCES})
target_include_directories(fwu_core PUBLIC include)

if(EXISTS ${CMAKE_SOURCE_DIR}/src/bootsim_main.cpp)
    add_executable(bootsim src/bootsim_main.cpp)
    target_link_libraries(bootsim PRIVATE fwu_core)
endif()

file(GLOB FWU_TESTS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/*.cpp)
if(FWU_TESTS)
    enable_testing()
    add_executable(unit_tests ${FWU_TESTS})
    target_link_libraries(unit_tests PRIVATE fwu_core)
    add_test(NAME unit_tests COMMAND unit_tests)
endif()
