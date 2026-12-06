#pragma once

#include <optional>
#include <string>

namespace dross {

/**
 * @brief XDG Base Directory Specification implementation for proper app data storage.
 *
 * The xdg class implements the XDG Base Directory Specification, which defines
 * standard locations for application data, configuration, cache, and state files
 * on Unix-like systems. This ensures applications store their data in appropriate
 * locations that integrate well with the desktop environment and user expectations.
 *
 * Key features:
 * - XDG Base Directory Specification compliance
 * - Automatic fallback to standard directories when XDG variables are unset
 *   or empty
 * - Application-specific subdirectory paths
 * - Cross-platform compatibility (Unix-like systems primarily)
 *
 * XDG directories:
 * - Config: User-specific configuration files
 * - Data: User-specific data files
 * - Cache: User-specific non-essential cached data
 * - State: User-specific state data (logs, history, etc.)
 *
 * Environment variables used:
 * - XDG_CONFIG_HOME (default: ~/.config)
 * - XDG_DATA_HOME (default: ~/.local/share)
 * - XDG_CACHE_HOME (default: ~/.cache)
 * - XDG_STATE_HOME (default: ~/.local/state)
 *
 * An empty or relative path in these variables is ignored, as the
 * specification asks, and the default is used instead. The defaults are
 * under path::home(), which returns only an absolute path.
 *
 * @code
 * // Application-specific XDG directories
 * dross::xdg app_dirs{"myapp"};
 *
 * // Get configuration directory
 * if (auto config_dir = app_dirs.config_home()) {
 *     dross::path config_file = dross::path{*config_dir}.append("config.toml");
 *     // Store configuration in ~/.config/myapp/config.toml
 * }
 *
 * // Get data directory
 * if (auto data_dir = app_dirs.data_home()) {
 *     dross::path db_file = dross::path{*data_dir}.append("database.sqlite");
 *     // Store data in ~/.local/share/myapp/database.sqlite
 * }
 *
 * // Get cache directory
 * if (auto cache_dir = app_dirs.cache_home()) {
 *     dross::path cache_file = dross::path{*cache_dir}.append("thumbnails");
 *     // Store cache in ~/.cache/myapp/thumbnails
 * }
 * @endcode
 *
 * Platform compatibility:
 * - The specification targets Linux and other Unix-like systems
 * - The same dot-directories are built on macOS, whose own conventions
 *   place application data elsewhere
 */
class xdg {
public:
    /**
     * @brief Construct XDG directory helper for a specific application.
     * @param app_name The name of the application, used as the subdirectory name
     *
     * Creates an XDG directory helper that returns application-specific
     * subdirectory paths within the standard XDG base directories. It does
     * not create them. The application name is used as the subdirectory name.
     *
     * The application name should be:
     * - A valid directory name (no path separators)
     * - Unique to your application
     * - Following naming conventions (lowercase, hyphens for separation)
     *
     * @code
     * dross::xdg app_dirs{"my-awesome-app"};
     * // Names directories like ~/.config/my-awesome-app/
     * @endcode
     */
    explicit xdg(std::string app_name);

    /**
     * @brief Get the application's configuration directory.
     * @return Optional containing the config directory path, or std::nullopt on error
     *
     * Returns the application-specific configuration directory according to
     * XDG Base Directory Specification:
     * - Uses $XDG_CONFIG_HOME/app_name if XDG_CONFIG_HOME is set and not empty
     * - Falls back to $HOME/.config/app_name
     * - Returns std::nullopt if HOME cannot be determined
     *
     * The returned directory may not exist yet. Use path::mkdir() to create it.
     *
     * @code
     * dross::xdg app{"myapp"};
     * if (auto config_dir = app.config_home()) {
     *     // Typically returns something like "/home/user/.config/myapp"
     *     dross::path config_path{*config_dir};
     *     if (auto result = dross::path::mkdir(config_path.string())) {
     *         // Directory ready for config files, whether just created or
     *         // already there
     *     }
     * }
     * @endcode
     */
    [[nodiscard]] std::optional<std::string> config_home() const;

    /**
     * @brief Get the application's data directory.
     * @return Optional containing the data directory path, or std::nullopt on error
     *
     * Returns the application-specific data directory according to
     * XDG Base Directory Specification:
     * - Uses $XDG_DATA_HOME/app_name if XDG_DATA_HOME is set and not empty
     * - Falls back to $HOME/.local/share/app_name
     * - Returns std::nullopt if HOME cannot be determined
     *
     * Use this directory for application data files, databases, etc.
     */
    [[nodiscard]] std::optional<std::string> data_home() const;

    /**
     * @brief Get the application's cache directory.
     * @return Optional containing the cache directory path, or std::nullopt on error
     *
     * Returns the application-specific cache directory according to
     * XDG Base Directory Specification:
     * - Uses $XDG_CACHE_HOME/app_name if XDG_CACHE_HOME is set and not empty
     * - Falls back to $HOME/.cache/app_name
     * - Returns std::nullopt if HOME cannot be determined
     *
     * Use this directory for non-essential cached data that can be regenerated.
     * Cache files may be deleted by system cleanup tools.
     */
    [[nodiscard]] std::optional<std::string> cache_home() const;

    /**
     * @brief Get the application's state directory.
     * @return Optional containing the state directory path, or std::nullopt on error
     *
     * Returns the application-specific state directory according to
     * XDG Base Directory Specification:
     * - Uses $XDG_STATE_HOME/app_name if XDG_STATE_HOME is set and not empty
     * - Falls back to $HOME/.local/state/app_name
     * - Returns std::nullopt if HOME cannot be determined
     *
     * Use this directory for state data like logs, history, recently used files, etc.
     * This data should persist between application runs but is not user configuration.
     */
    [[nodiscard]] std::optional<std::string> state_home() const;

private:
    std::string _name;  ///< Application name used as the subdirectory name
};

}  // namespace dross
