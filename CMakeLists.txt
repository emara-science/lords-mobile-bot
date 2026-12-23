cmake_minimum_required(VERSION 3.10)

project(LordsMobileBot VERSION 1.0.2 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(client
    src/main.c
    src/connection.c
    src/log.c
    src/protocol.c
    src/des.c
    src/map_point.c
    src/command.c
    src/bank.c
    src/reports.c
    src/config.c
    src/cloud_sync.c
)

target_compile_definitions(client PRIVATE
    VERSION="${PROJECT_VERSION}"
)

target_include_directories(client PRIVATE include)

option(SEALBOT_ENABLE_WARNINGS "Enable additional compiler warnings" ON)
option(SEALBOT_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    if(SEALBOT_ENABLE_WARNINGS)
        target_compile_options(client PRIVATE -Wall -Wextra -Wpedantic -Wformat=2)
    endif()

    if(SEALBOT_ENABLE_SANITIZERS)
        target_compile_options(client PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        set_property(TARGET client APPEND_STRING PROPERTY LINK_FLAGS " -fsanitize=address,undefined")
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(test_packet_reader tests/test_packet_reader.c)
    target_include_directories(test_packet_reader PRIVATE include)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        if(SEALBOT_ENABLE_WARNINGS)
            target_compile_options(test_packet_reader PRIVATE -Wall -Wextra -Wpedantic -Wformat=2)
        endif()
        if(SEALBOT_ENABLE_SANITIZERS)
            target_compile_options(test_packet_reader PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            set_property(TARGET test_packet_reader APPEND_STRING PROPERTY LINK_FLAGS " -fsanitize=address,undefined")
        endif()
    endif()
    add_test(NAME packet_reader COMMAND test_packet_reader)

    add_executable(test_reports tests/test_reports.c src/reports.c)
    target_include_directories(test_reports PRIVATE include)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        if(SEALBOT_ENABLE_WARNINGS)
            target_compile_options(test_reports PRIVATE -Wall -Wextra -Wpedantic -Wformat=2)
        endif()
        if(SEALBOT_ENABLE_SANITIZERS)
            target_compile_options(test_reports PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            set_property(TARGET test_reports APPEND_STRING PROPERTY LINK_FLAGS " -fsanitize=address,undefined")
        endif()
    endif()
    add_test(NAME report_parser COMMAND test_reports)
endif()

if(WIN32)
    target_link_libraries(client PRIVATE ws2_32 winhttp)
else()
    find_package(CURL REQUIRED)
    target_link_libraries(client PRIVATE CURL::libcurl)
endif()
