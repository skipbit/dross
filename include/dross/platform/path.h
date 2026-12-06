#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace dross {

/**
 * @brief Filesystem path operations with error handling.
 *
 * The path class provides a safe wrapper around filesystem operations
 * using std::filesystem as the underlying implementation. It uses
 * std::expected for operations that may fail and std::optional for operations
 * that may not return a value.
 *
 * Key features:
 * - POSIX path handling with "/" as the separator
 * - Safe error handling with std::expected and std::optional
 * - Path expansion and resolution
 * - Directory creation with proper error reporting
 * - Integration with std::filesystem
 *
 * Error handling:
 * - Uses std::expected<path, std::filesystem::filesystem_error> for fallible operations
 * - Uses std::optional<path> for operations that may not return a value
 * - No exceptions thrown directly, but std::filesystem ones propagate:
 *   exists() and the default constructor call throwing std::filesystem
 *   functions
 *
 * Performance characteristics:
 * - Thin wrapper over std::filesystem with minimal overhead
 * - Path operations are typically O(1) or O(path_length)
 * - Filesystem I/O operations depend on underlying system performance
 *
 * Thread safety:
 * - Path objects are not thread-safe for modification
 * - Const operations are thread-safe
 * - Filesystem operations may have race conditions inherent to the filesystem
 *
 * @code
 * // Basic path operations
 * dross::path config_path{std::string{"~/.config/myapp"}};
 * if (auto expanded = config_path.expand()) {
 *     std::cout << "Expanded path: " << expanded->string() << std::endl;
 * }
 *
 * // Directory creation
 * dross::path new_dir{std::string{"/tmp/myapp/data"}};
 * if (auto result = dross::path::mkdir(new_dir.string())) {
 *     std::cout << "Directory ready: " << result->string() << std::endl;
 * } else {
 *     std::cerr << "Failed to create directory: " << result.error().what() << std::endl;
 * }
 *
 * // Path building
 * if (auto home = dross::path::home()) {
 *     dross::path config_file = home->append("myapp").append("config.toml");
 *     if (config_file.exists()) {
 *         // Process config file
 *     }
 * }
 * @endcode
 */
class path {
public:
    /**
     * @brief Create a directory from a string path.
     * @param dir_path The directory path to create as a string
     * @return Expected containing the directory path on success, or filesystem_error on failure
     *
     * Creates the specified directory and any necessary parent directories.
     * Succeeds both when it creates the directory and when dir_path is
     * already a directory — the call is idempotent. It fails only when the
     * underlying std::filesystem::create_directories call reports an
     * actual error. See the std::filesystem::path overload for the
     * failure and safety notes.
     *
     * A bare string literal also matches the std::filesystem::path overload
     * and is ambiguous, so name std::string.
     *
     * @code
     * if (auto result = dross::path::mkdir(std::string{"/tmp/myapp/data"})) {
     *     std::cout << "Ready: " << result->string() << std::endl;
     * } else {
     *     std::cerr << "Error: " << result.error().what() << std::endl;
     * }
     * @endcode
     */
    [[nodiscard]] static std::expected<path, std::filesystem::filesystem_error> mkdir(const std::string& dir_path);

    /**
     * @brief Create a directory from a filesystem::path.
     * @param dir_path The directory path to create as a filesystem::path
     * @return Expected containing the directory path on success, or filesystem_error on failure
     *
     * Creates the specified directory and any necessary parent
     * directories. Succeeds both when it creates the directory and
     * when dir_path is already a directory — the call is idempotent,
     * closer to "ensure this directory exists" than a strict create. It
     * fails only when std::filesystem::create_directories reports an
     * actual error, for example when a path component exists and is not
     * a directory. An empty dir_path is not taken as an existing
     * directory: it fails. The operation is not atomic — directories created
     * before the failure may remain. Some failures are rejected before
     * anything is created at all. Because an already-present directory is
     * accepted without inspection, a directory, or a symbolic link that
     * resolves to one, left there by another party is accepted too.
     * Checking beforehand does not close that gap — the check and the use
     * are separate operations, and the entry can be replaced in between.
     * This call does not check who owns the directories along the path,
     * what their permissions are, or where any links beneath them point,
     * and it does not set the permissions of the directories it creates:
     * those are left to the platform's default for new directories, which
     * can be group- or world-writable. A caller who needs any of that has
     * to arrange it separately. This overload holds the logic; the
     * std::string one forwards to it.
     */
    [[nodiscard]] static std::expected<path, std::filesystem::filesystem_error> mkdir(const std::filesystem::path& dir_path);

    /**
     * @brief Get the user's home directory.
     * @return Optional containing the home directory path, or std::nullopt if not determinable
     *
     * Reads the $HOME environment variable, and falls back to the password
     * database entry of the current user when it is not set, is empty or
     * is a relative path. A home directory that is not an absolute path is
     * ignored from either source, so std::nullopt is returned when neither
     * gives an absolute one.
     *
     * @code
     * if (auto home = dross::path::home()) {
     *     dross::path config = home->append(".config");
     * } else {
     *     // Handle case where home directory cannot be determined
     * }
     * @endcode
     */
    [[nodiscard]] static std::optional<path> home();

    /**
     * @brief Get the path separator.
     * @return String containing the path separator, always "/"
     *
     * Useful for building paths manually or for display purposes.
     */
    [[nodiscard]] static std::string separator();

    /**
     * @brief Default constructor holding the current working directory.
     *
     * Resolves "." to an absolute path, so the result is the working
     * directory at the time of construction, not an empty path. Uses the
     * throwing form of std::filesystem::absolute.
     */
    path();

    /**
     * @brief Construct a path from a string.
     * @param path_str The path string to construct from
     *
     * Creates a path object from the given string. The string is interpreted
     * using the native path format for the current platform.
     *
     * A bare string literal also matches the std::filesystem::path
     * constructor and is ambiguous, so name std::string:
     * path{std::string{"/tmp"}}.
     */
    path(std::string path_str);  // NOLINT(hicpp-explicit-conversions): a path is made from its text on purpose

    /**
     * @brief Construct a path from a std::filesystem::path.
     * @param fs_path The filesystem path to construct from
     *
     * Creates a path object wrapping the given std::filesystem::path.
     */
    path(std::filesystem::path fs_path);  // NOLINT(hicpp-explicit-conversions): as std::filesystem::path is the same path

    /**
     * @brief Check if the path exists in the filesystem.
     * @return true if the path exists (file or directory), false otherwise
     *
     * Checks whether the path refers to an existing filesystem entity.
     * This includes files, directories, symbolic links, and other filesystem objects.
     *
     * Uses the throwing form of std::filesystem::exists. A path that is
     * merely absent yields false, but an error while querying it — an
     * over-long name, or a directory the process may not traverse — escapes
     * as a std::filesystem::filesystem_error.
     */
    [[nodiscard]] bool exists() const;

    /**
     * @brief Append a path component to this path.
     * @param component The path component to append
     * @return New path object with the component appended
     *
     * Creates a new path by appending the given component using the
     * platform-appropriate path separator. Does not modify this path object.
     *
     * @code
     * dross::path base{std::string{"/usr/local"}};
     * dross::path full = base.append("bin").append("myapp");
     * // Result: "/usr/local/bin/myapp"
     * @endcode
     */
    [[nodiscard]] path append(const std::string& component) const;

    /**
     * @brief Get the string representation of the path.
     * @return String representation of the path
     *
     * Returns the path as a string, with "/" between the components.
     */
    [[nodiscard]] std::string string() const;

    /**
     * @brief Expand user home directory (~) in the path.
     * @return Expected containing the expanded path on success, or filesystem_error on failure
     *
     * Expands tilde (~) notation to the actual home directory path, then
     * canonicalises the result — the returned path has symbolic links
     * resolved. Because canonicalisation requires the target to exist,
     * expand() returns unexpected when the expanded path does not (yet)
     * exist. Only "~" alone or a path starting with "~/" is expanded. Any
     * other path, including "~name" and "~user/...", is returned unchanged
     * and always succeeds.
     *
     * @code
     * dross::path user_config{std::string{"~/.config/myapp"}};
     * if (auto expanded = user_config.expand()) {
     *     // expanded contains something like "/home/user/.config/myapp"
     * } else {
     *     // Suppose the target does not exist yet. mkdir() does not
     *     // expand ~, so build the path from path::home() before
     *     // creating it.
     * }
     * @endcode
     */
    [[nodiscard]] std::expected<path, std::filesystem::filesystem_error> expand() const;

    /**
     * @brief Resolve the path to an absolute, canonical form.
     * @return Expected containing the resolved path on success, or filesystem_error on failure
     *
     * Converts the path to an absolute path and resolves any symbolic links,
     * "." and ".." components. The resulting path is in canonical form.
     * It first expands "~" alone or a leading "~/" as expand() does, so any
     * other path starting with "~" is resolved against the working
     * directory.
     *
     * @code
     * dross::path relative{std::string{"../config/../data/file.txt"}};
     * if (auto resolved = relative.resolve()) {
     *     // resolved contains the canonical absolute path
     * }
     * @endcode
     */
    [[nodiscard]] std::expected<path, std::filesystem::filesystem_error> resolve() const;

    /**
     * @brief Convert to string representation.
     * @return String representation of the path
     *
     * The same as string(), for a cast such as static_cast<std::string>(p).
     */
    explicit operator std::string() const;

    /**
     * @brief Convert to std::filesystem::path.
     * @return The underlying std::filesystem::path object
     *
     * Provides access to the underlying std::filesystem::path for
     * interoperability with standard library filesystem operations.
     */
    operator std::filesystem::path() const;  // NOLINT(hicpp-explicit-conversions): passes a path to std::filesystem

private:
    std::filesystem::path _path;
};

}  // namespace dross
