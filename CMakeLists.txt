cmake_minimum_required(VERSION 3.16)
project(calc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
option(CALC_ENABLE_TSAN "Enable ThreadSanitizer instrumentation" OFF)

include(FetchContent)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_BENCH OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    mathlib
    GIT_REPOSITORY https://github.com/cutelven0k/mathlib.git
    GIT_TAG master
)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
)
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG v1.17.0
)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.17.0
)

FetchContent_MakeAvailable(mathlib nlohmann_json spdlog)

option(CALC_ENABLE_POSTGRES "Enable PostgreSQL" ON)
set(CALC_HAS_POSTGRES OFF)
if(CALC_ENABLE_POSTGRES)
    find_package(PostgreSQL QUIET)
    if(PostgreSQL_FOUND)
        set(CALC_HAS_POSTGRES ON)
    else()
        message(STATUS "PostgreSQL not found; building without PostgreSQL")
    endif()
endif()

file(GLOB CALC_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_LIST_DIR}/src/*.cpp
)
if(NOT CALC_HAS_POSTGRES)
    list(REMOVE_ITEM CALC_SOURCES
        ${CMAKE_CURRENT_LIST_DIR}/src/pg.cpp
        ${CMAKE_CURRENT_LIST_DIR}/src/pg_store.cpp
    )
endif()

# Ensure new files are included
list(APPEND CALC_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/client_session.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/signal_watcher.cpp
)

add_executable(calc ${CALC_SOURCES})

if(CALC_ENABLE_TSAN)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        message(FATAL_ERROR "CALC_ENABLE_TSAN requires GCC or Clang")
    endif()
    target_compile_options(calc PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(calc PRIVATE -fsanitize=thread)
endif()

target_link_libraries(calc PRIVATE
    mathlib::mathlib
    nlohmann_json::nlohmann_json
    spdlog::spdlog
)
if(CALC_HAS_POSTGRES)
    target_link_libraries(calc PRIVATE PostgreSQL::PostgreSQL)
endif()
target_compile_definitions(calc PRIVATE
    $<$<BOOL:${CALC_HAS_POSTGRES}>:CALC_HAS_POSTGRES>
)
target_include_directories(calc
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

set(CMAKE_CXX_CLANG_TIDY "clang-tidy;--warnings-as-errors=*;--format-style=file")

find_program(CLANG_FORMAT NAMES clang-format)
if(CLANG_FORMAT)
    file(GLOB_RECURSE FORMAT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/include/*.h
    )
    add_custom_target(clang-format
        COMMAND ${CLANG_FORMAT} -i ${FORMAT_SOURCES} --style=WebKit
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Running clang-format"
    )
endif()

include(CTest)
if(BUILD_TESTING)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    set(CALC_TEST_SOURCES ${CALC_SOURCES})
    list(REMOVE_ITEM CALC_TEST_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/main.cpp)

    add_executable(calc_tests
        tests/math_tests.cpp
        tests/service_tests.cpp
        tests/error_code_tests.cpp
        tests/app_tests.cpp
        ${CALC_TEST_SOURCES}
    )
    if(CALC_ENABLE_TSAN)
        target_compile_options(calc_tests PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
        target_link_options(calc_tests PRIVATE -fsanitize=thread)
        target_compile_definitions(calc_tests PRIVATE CALC_TSAN_BUILD=1)
    endif()
    target_link_libraries(calc_tests PRIVATE
        GTest::gtest_main
        mathlib::mathlib
        nlohmann_json::nlohmann_json
        spdlog::spdlog
    )
    if(CALC_HAS_POSTGRES)
        target_link_libraries(calc_tests PRIVATE PostgreSQL::PostgreSQL)
    endif()
    target_compile_definitions(calc_tests PRIVATE
        $<$<BOOL:${CALC_HAS_POSTGRES}>:CALC_HAS_POSTGRES>
    )
    target_include_directories(calc_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
    )

    include(GoogleTest)
    if(CALC_ENABLE_TSAN)
        add_test(NAME calc_tests COMMAND calc_tests)
    else()
        gtest_discover_tests(calc_tests)
    endif()
endif()

include(GNUInstallDirs)
option(CALC_INSTALL_SYSTEMD_UNIT "Install calc.service systemd unit" ON)
set(CALC_SYSTEMD_UNIT_DIR "${CMAKE_INSTALL_LIBDIR}/systemd/system" CACHE PATH "Installation directory for systemd units")

install(TARGETS calc
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(CALC_INSTALL_SYSTEMD_UNIT AND UNIX AND NOT APPLE)
    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/systemd/calc.service.in
        ${CMAKE_CURRENT_BINARY_DIR}/calc.service
        @ONLY
    )
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/calc.service
        DESTINATION ${CALC_SYSTEMD_UNIT_DIR}
    )
endif()
