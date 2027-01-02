cmake_minimum_required(VERSION 3.16)
project(TinyLog VERSION 2.0.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(TINYLOG_IS_TOP_LEVEL ON)
else()
    set(TINYLOG_IS_TOP_LEVEL OFF)
endif()

option(TINYLOG_BUILD_TESTS "Build TinyLog unit tests" ${TINYLOG_IS_TOP_LEVEL})
option(TINYLOG_BUILD_EXAMPLES "Build TinyLog examples" ${TINYLOG_IS_TOP_LEVEL})
option(TINYLOG_BUILD_BENCH "Build TinyLog benchmarks" OFF)

find_package(Threads REQUIRED)
find_package(ZLIB)

add_library(tinylog src/tlog.c src/tlog_compat.c)
add_library(TinyLog::tinylog ALIAS tinylog)

target_include_directories(tinylog PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(tinylog PUBLIC c_std_99)
target_link_libraries(tinylog PUBLIC Threads::Threads)
set_target_properties(tinylog PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(ZLIB_FOUND)
    target_compile_definitions(tinylog PUBLIC TINYLOG_HAVE_ZLIB=1)
    target_link_libraries(tinylog PRIVATE ZLIB::ZLIB)
    set(TINYLOG_PC_PRIVATE_LIBS "-lpthread -lz")
    set(TINYLOG_USE_ZLIB 1)
else()
    set(TINYLOG_PC_PRIVATE_LIBS "-lpthread")
    set(TINYLOG_USE_ZLIB 0)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tinylog PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TINYLOG_BUILD_TESTS)
    enable_testing()
    foreach(name test_file test_filter test_rotate test_threads test_async test_queue test_fork test_sink test_compress test_multiproc test_compat)
        add_executable(${name} tests/${name}.c)
        target_link_libraries(${name} PRIVATE TinyLog::tinylog)
        if(ZLIB_FOUND)
            target_link_libraries(${name} PRIVATE ZLIB::ZLIB)
        endif()
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME ${name} COMMAND ${name})
    endforeach()
endif()

if(TINYLOG_BUILD_BENCH)
    add_executable(tinylog_bench bench/bench.c)
    target_link_libraries(tinylog_bench PRIVATE TinyLog::tinylog)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(tinylog_bench PRIVATE -O2 -Wall -Wextra -Wpedantic)
    endif()
endif()

if(TINYLOG_BUILD_EXAMPLES)
    add_executable(tinylog_example examples/basic/main.c)
    target_link_libraries(tinylog_example PRIVATE TinyLog::tinylog)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(tinylog_example PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

# --- install / export -------------------------------------------------------

install(TARGETS tinylog EXPORT TinyLogTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

set(TINYLOG_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/TinyLog")

configure_package_config_file(
    cmake/TinyLogConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/TinyLogConfig.cmake"
    INSTALL_DESTINATION "${TINYLOG_CMAKE_INSTALL_DIR}")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/TinyLogConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/TinyLogConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/TinyLogConfigVersion.cmake"
    DESTINATION "${TINYLOG_CMAKE_INSTALL_DIR}")
install(EXPORT TinyLogTargets
    FILE TinyLogTargets.cmake
    NAMESPACE TinyLog::
    DESTINATION "${TINYLOG_CMAKE_INSTALL_DIR}")

configure_file(cmake/tinylog.pc.in "${CMAKE_CURRENT_BINARY_DIR}/tinylog.pc" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/tinylog.pc"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
