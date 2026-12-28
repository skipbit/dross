cmake_minimum_required(VERSION 3.20)

# Git tags are the source of truth for the version, so it is resolved here
# rather than written down. See cmake/ProjectVersion.cmake.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/ProjectVersion.cmake)
dross_version_detect(DROSS_VERSION DROSS_GIT_DESCRIBE "${CMAKE_CURRENT_SOURCE_DIR}")

project(dross VERSION ${DROSS_VERSION} LANGUAGES CXX)

message(STATUS "Version: ${PROJECT_VERSION} (${DROSS_GIT_DESCRIBE})")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Modern CMake package support
include(CMakePackageConfigHelpers)

# The gRPC part needs gRPC installed where CMake finds it, so it is built only
# when asked for. See src/ipc/grpc/CMakeLists.txt.
option(DROSS_WITH_GRPC "build dross::grpc, the gRPC part" OFF)
set(DROSS_GRPC_MINIMUM_VERSION 1.51)
set(DROSS_PROTOBUF_MINIMUM_VERSION 3.21)

add_subdirectory(${PROJECT_SOURCE_DIR}/src)

# enable_testing() registers the test tree with ctest only when it runs at the
# top level, so it lives here rather than in test/CMakeLists.txt. The tests
# belong to this project's own builds: a consumer that adds dross as a
# subdirectory should inherit neither them nor the GoogleTest download they
# pull in.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()
    add_subdirectory(${PROJECT_SOURCE_DIR}/test)
endif()

# Generate and install package config files
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/drossConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/drossConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dross
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/drossConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    # While the major version is 0, a minor bump can change the ABI, and
    # SameMajorVersion would let an installed 0.9 answer a request for 0.1.
    # Restore SameMajorVersion once 1.0 is out.
    COMPATIBILITY SameMinorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/drossConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/drossConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dross
)

# Export targets for find_package
install(EXPORT drossTargets
    FILE drossTargets.cmake
    NAMESPACE dross::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dross
)

# pkg-config support. An absolute directory is written as it is rather than
# appended to the prefix.
set(DROSS_PC_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
if(NOT IS_ABSOLUTE "${DROSS_PC_LIBDIR}")
    set(DROSS_PC_LIBDIR "\${exec_prefix}/${DROSS_PC_LIBDIR}")
endif()
set(DROSS_PC_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}")
if(NOT IS_ABSOLUTE "${DROSS_PC_INCLUDEDIR}")
    set(DROSS_PC_INCLUDEDIR "\${prefix}/${DROSS_PC_INCLUDEDIR}")
endif()

# See the same condition in src/CMakeLists.txt.
set(DROSS_PC_PLATFORM_LIBS "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(DROSS_PC_PLATFORM_LIBS " -lrt")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/dross.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/dross.pc"
    @ONLY
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/dross.pc"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
