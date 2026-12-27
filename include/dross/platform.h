/**
 * @file platform.h
 * @brief Platform abstraction layer providing cross-platform utilities.
 *
 * This header provides access to platform-specific functionality in a
 * cross-platform manner. It includes utilities for environment variable
 * access, filesystem operations, ownership of file descriptors, and XDG
 * Base Directory specification support for proper application data storage.
 *
 * Key features:
 * - Environment variable access with safe error handling
 * - Cross-platform filesystem path operations
 * - An owner that closes a file descriptor
 * - XDG Base Directory specification compliance on Unix-like systems
 * - Modern C++23 error handling with std::optional and std::expected
 *
 * Usage:
 * @code
 * #include <dross/platform.h>
 *
 * // Environment variables
 * if (auto home = dross::environment::value("HOME")) {
 *     std::cout << "Home: " << *home << std::endl;
 * }
 *
 * // Filesystem operations
 * dross::path config_dir =
 *     dross::path::home().value_or(dross::path{std::string{"/tmp"}}).append("myapp");
 * if (auto result = dross::path::mkdir(config_dir.string()); result) {
 *     // Directory created, or already there
 * }
 *
 * // XDG directories
 * dross::xdg app_dirs{"myapp"};
 * if (auto config = app_dirs.config_home()) {
 *     dross::path config_file = dross::path{*config}.append("config.toml");
 * }
 * @endcode
 *
 * Error handling:
 * - Uses std::optional for operations that may not return a value
 * - Uses std::expected for operations that may fail with detailed error info
 * - The platform layer throws nothing of its own, but std::filesystem
 * exceptions do propagate: see path::exists() and the default path
 * constructor
 *
 * Platform support:
 * - POSIX systems; Linux and macOS are the ones tested
 * - XDG specification support on those systems
 */

#pragma once

#include <dross/platform/environment.h>
#include <dross/platform/file_descriptor.h>
#include <dross/platform/path.h>
#include <dross/platform/xdg.h>

/**
 * @brief Platform abstraction namespace containing cross-platform utilities.
 *
 * The platform layer provides safe, cross-platform access to system
 * functionality including environment variables, filesystem operations,
 * and standard directory locations.
 */