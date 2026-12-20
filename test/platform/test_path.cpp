#include "dross/platform/path.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <pwd.h>
#include <string>
#include <system_error>
#include <tuple>
#include <unistd.h>
#include <utility>

namespace {

// Process-unique scratch directory (CWE-377: never a predictable fixed
// name). Removes itself and everything created inside it on destruction,
// including when a test exits early via an ASSERT_* failure: ASSERT_*
// returns from the test function rather than throwing, so the stack still
// unwinds normally and the destructor still runs.
class scoped_temp_dir {
public:
    scoped_temp_dir()
        : _path(std::filesystem::temp_directory_path()
                / ("dross_path_test_" + std::to_string(::getpid()) + "_" + std::to_string(next_id())))
    {
        std::filesystem::create_directories(_path);
    }

    ~scoped_temp_dir()
    {
        std::error_code ignored;
        std::filesystem::remove_all(_path, ignored);
    }

    scoped_temp_dir(const scoped_temp_dir&) = delete;
    scoped_temp_dir(scoped_temp_dir&&) = delete;
    scoped_temp_dir& operator=(const scoped_temp_dir&) = delete;
    scoped_temp_dir& operator=(scoped_temp_dir&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const
    {
        return _path;
    }

private:
    static unsigned next_id()
    {
        static unsigned next = 0;
        return next++;
    }

    std::filesystem::path _path;
};

// Saves and restores a single environment variable across a test, even
// when the test exits early via an ASSERT_* failure. Restores "unset" as
// unset rather than as an empty string.
class scoped_env_var {
public:
    explicit scoped_env_var(std::string name)
        : _name(std::move(name))
    {
        if (const char* v = std::getenv(_name.c_str())) {
            _original = std::string(v);
        }
    }

    ~scoped_env_var()
    {
        if (_original) {
            setenv(_name.c_str(), _original->c_str(), 1);
        } else {
            unsetenv(_name.c_str());
        }
    }

    scoped_env_var(const scoped_env_var&) = delete;
    scoped_env_var(scoped_env_var&&) = delete;
    scoped_env_var& operator=(const scoped_env_var&) = delete;
    scoped_env_var& operator=(scoped_env_var&&) = delete;

    void set(const std::string& value) const
    {
        setenv(_name.c_str(), value.c_str(), 1);
    }

    void unset() const
    {
        unsetenv(_name.c_str());
    }

private:
    std::string _name;
    std::optional<std::string> _original;
};

void write_regular_file(const std::filesystem::path& p)
{
    std::ofstream out(p);
    out << "content";
}

}  // namespace

// --- path::mkdir -------------------------------------------------------

TEST(path_test, mkdir_creates_a_new_directory)
{
    const scoped_temp_dir base;
    const auto target = base.path() / "created";

    const auto result = dross::path::mkdir(target.string());

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), target.string());
    EXPECT_TRUE(std::filesystem::is_directory(target));
}

TEST(path_test, mkdir_creates_nested_parent_directories)
{
    const scoped_temp_dir base;
    const auto target = base.path() / "a" / "b" / "c";

    const auto result = dross::path::mkdir(target.string());

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(std::filesystem::is_directory(target));
}

TEST(path_test, mkdir_on_an_existing_directory_succeeds)
{
    const scoped_temp_dir base;

    const auto result = dross::path::mkdir(base.path().string());

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), base.path().string());
}

TEST(path_test, mkdir_called_twice_on_the_same_directory_succeeds_both_times)
{
    const scoped_temp_dir base;
    const auto target = base.path() / "repeat";

    const auto first = dross::path::mkdir(target.string());
    const auto second = dross::path::mkdir(target.string());

    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->string(), target.string());
}

TEST(path_test, mkdir_fails_when_a_path_component_is_a_regular_file)
{
    // The true-failure case is exercised through ENOTDIR (a parent path
    // component that is a regular file) rather than through a permission
    // failure, so the assertion still holds when the suite runs as root,
    // where permission checks are bypassed.
    const scoped_temp_dir base;
    const auto blocking_file = base.path() / "not_a_directory";
    write_regular_file(blocking_file);
    const auto target = blocking_file / "child";

    const auto result = dross::path::mkdir(target.string());

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().code().value(), 0);
}

TEST(path_test, mkdir_target_is_an_existing_regular_file)
{
    // Boundary case: the target itself already exists but is not a
    // directory. This must not be folded into the "existing directory"
    // success case.
    const scoped_temp_dir base;
    const auto target = base.path() / "already_a_file";
    write_regular_file(target);

    const auto result = dross::path::mkdir(target.string());

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().code().value(), 0);
}

TEST(path_test, mkdir_with_an_empty_path)
{
    // Boundary case: an empty path must not be silently accepted as an
    // "already exists" success.
    const auto result = dross::path::mkdir(std::string{});

    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().code().value(), 0);
}

TEST(path_test, mkdir_on_a_symlink_that_resolves_to_a_directory_succeeds)
{
    // Documented behavior: an already-present directory is accepted
    // without inspection, and that includes a symbolic link that
    // resolves to one.
    const scoped_temp_dir base;
    const auto real_dir = base.path() / "real_dir";
    std::filesystem::create_directories(real_dir);
    const auto link = base.path() / "link_to_dir";
    std::filesystem::create_directory_symlink(real_dir, link);

    const auto result = dross::path::mkdir(link.string());

    ASSERT_TRUE(result.has_value());
}

// --- path::home ----------------------------------------------------------

TEST(path_test, home_uses_the_password_database_when_home_is_empty)
{
    const scoped_env_var home("HOME");
    home.set("");
    const struct passwd* pw = getpwuid(getuid());
    if (pw == nullptr || pw->pw_dir == nullptr || pw->pw_dir[0] == '\0') {
        GTEST_SKIP() << "the password database has no home directory for this user";
    }
    const std::string pw_dir = pw->pw_dir;

    const auto result = dross::path::home();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), dross::path{ pw_dir }.string());
}

TEST(path_test, home_uses_the_password_database_when_home_is_relative)
{
    const scoped_env_var home("HOME");
    home.set("relative/home");
    const struct passwd* pw = getpwuid(getuid());
    if (pw == nullptr || pw->pw_dir == nullptr || ! std::filesystem::path{ pw->pw_dir }.is_absolute()) {
        GTEST_SKIP() << "the password database has no absolute home directory for this user";
    }
    const std::string pw_dir = pw->pw_dir;

    const auto result = dross::path::home();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), dross::path{ pw_dir }.string());
}

// getpwuid() returns storage shared by the whole process, which another
// thread may be reading, so home() reads the password database without it.
TEST(path_test, home_leaves_an_entry_from_getpwuid_unchanged)
{
    const scoped_env_var home("HOME");
    home.unset();
    const struct passwd* own = getpwuid(getuid());
    if (own == nullptr || own->pw_dir == nullptr) {
        GTEST_SKIP() << "the password database has no home directory for this user";
    }
    const std::string own_dir = own->pw_dir;
    const struct passwd* root = getpwuid(0);
    if (root == nullptr || root->pw_dir == nullptr || own_dir == root->pw_dir) {
        GTEST_SKIP() << "the entries for root and this user have the same home directory";
    }
    const std::string root_dir = root->pw_dir;

    std::ignore = dross::path::home();

    EXPECT_EQ(std::string{ root->pw_dir }, root_dir);
}

// --- path::expand --------------------------------------------------------

TEST(path_test, expand_of_a_tilde_path_matches_a_freshly_computed_canonical_path)
{
    const dross::path p{ std::string{ "~" } };

    const auto result = p.expand();

    ASSERT_TRUE(result.has_value());
    const auto home = dross::path::home();
    ASSERT_TRUE(home.has_value());
    const auto expected = std::filesystem::canonical(std::filesystem::path{ home->string() });
    EXPECT_EQ(result->string(), expected.string());
}

TEST(path_test, expand_of_a_tilde_path_resolves_through_a_symlinked_home)
{
    const scoped_temp_dir base;
    const auto real_home = base.path() / "real_home";
    std::filesystem::create_directories(real_home);
    const auto home_link = base.path() / "home_link";
    std::filesystem::create_directory_symlink(real_home, home_link);

    const scoped_env_var home("HOME");
    home.set(home_link.string());

    const dross::path p{ std::string{ "~" } };
    const auto result = p.expand();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), std::filesystem::canonical(real_home).string());
}

TEST(path_test, expand_of_a_tilde_path_to_a_nonexistent_target_does_not_terminate)
{
    // Regression test: std::filesystem::canonical() throws on a missing
    // path. expand() must report that as std::unexpected instead of
    // letting the exception escape, which previously terminated the
    // process. Guard that the regression path is actually exercised: if
    // home() were nullopt, expand() would fail through the other branch
    // and this test would pass without ever reaching canonical().
    ASSERT_TRUE(dross::path::home().has_value());

    const std::string tilde_path = "~/dross_test_nonexistent_" + std::to_string(::getpid());
    const dross::path p{ tilde_path };

    const auto result = p.expand();

    EXPECT_FALSE(result.has_value());
}

TEST(path_test, expand_of_a_tilde_slash_path_joins_the_home_directory)
{
    const scoped_temp_dir base;
    std::filesystem::create_directories(base.path() / "x");
    const scoped_env_var home("HOME");
    home.set(base.path().string());

    const auto result = dross::path{ std::string{ "~/x" } }.expand();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), std::filesystem::canonical(base.path() / "x").string());
}

TEST(path_test, expand_of_a_name_starting_with_a_tilde_is_returned_unchanged)
{
    // The home directory holds the target the old rule produced, so the
    // test fails on the expansion itself and not on a missing file.
    const scoped_temp_dir base;
    std::filesystem::create_directories(base.path() / "backup.txt");
    std::filesystem::create_directories(base.path() / "root" / "x");
    const scoped_env_var home("HOME");
    home.set(base.path().string());

    for (const std::string original : { "~backup.txt", "~root/x" }) {
        SCOPED_TRACE(original);
        const auto result = dross::path{ original }.expand();

        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(result->string(), original);
    }
}

TEST(path_test, expand_of_a_non_tilde_path_is_returned_unchanged)
{
    const std::string original = "relative/does/not/exist";
    const dross::path p{ original };

    const auto result = p.expand();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), original);
}

// --- path::resolve ---------------------------------------------------------

TEST(path_test, resolve_of_an_existing_path_succeeds_in_canonical_form)
{
    const scoped_temp_dir base;
    const dross::path p{ base.path() };

    const auto result = p.resolve();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), std::filesystem::canonical(base.path()).string());
}

TEST(path_test, resolve_of_a_missing_path_returns_unexpected)
{
    const scoped_temp_dir base;
    const dross::path p{ base.path() / "does_not_exist" };

    const auto result = p.resolve();

    EXPECT_FALSE(result.has_value());
}

TEST(path_test, resolve_of_a_tilde_path_to_an_existing_target_resolves_under_home)
{
    const scoped_temp_dir base;
    std::filesystem::create_directories(base.path() / "x");

    const scoped_env_var home("HOME");
    home.set(base.path().string());

    const auto result = dross::path{ std::string{ "~/x" } }.resolve();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->string(), std::filesystem::canonical(base.path() / "x").string());
}

TEST(path_test, resolve_of_a_tilde_path_to_a_missing_target_returns_unexpected)
{
    const scoped_temp_dir base;

    const scoped_env_var home("HOME");
    home.set(base.path().string());

    const auto result = dross::path{ std::string{ "~/does_not_exist" } }.resolve();

    EXPECT_FALSE(result.has_value());
}

TEST(path_test, resolve_of_a_name_starting_with_a_tilde_does_not_use_home)
{
    const scoped_temp_dir base;
    std::filesystem::create_directories(base.path() / "backup.txt");

    const scoped_env_var home("HOME");
    home.set(base.path().string());

    const auto result = dross::path{ std::string{ "~backup.txt" } }.resolve();

    const auto under_home = std::filesystem::canonical(base.path() / "backup.txt").string();
    EXPECT_FALSE(result.has_value() && result->string() == under_home);
}

// --- path::exists / default constructor (pinning current, unmodified behavior) ---

TEST(path_test, exists_is_false_for_a_missing_path)
{
    const scoped_temp_dir base;
    const dross::path p{ base.path() / "does_not_exist" };

    EXPECT_FALSE(p.exists());
}

TEST(path_test, exists_is_true_for_a_present_path)
{
    const scoped_temp_dir base;
    const dross::path p{ base.path() };

    EXPECT_TRUE(p.exists());
}

TEST(path_test, default_constructor_refers_to_the_current_working_directory)
{
    const dross::path p;

    EXPECT_TRUE(std::filesystem::equivalent(std::filesystem::path(p), std::filesystem::current_path()));
}

TEST(path_test, append_joins_a_component_whatever_its_leading_separators)
{
    const dross::path base{ std::string{ "/a/b" } };

    EXPECT_EQ(base.append("c").string(), "/a/b/c");
    EXPECT_EQ(base.append("/c").string(), "/a/b/c");
    EXPECT_EQ(base.append("//c").string(), "/a/b/c");
    EXPECT_EQ(base.append("///c").string(), "/a/b/c");
    EXPECT_EQ(base.append("//server/share").string(), "/a/b/server/share");
}

TEST(path_test, append_of_only_separators_does_not_replace_the_path)
{
    const dross::path base{ std::string{ "/a/b" } };

    EXPECT_EQ(base.append("/").string(), "/a/b/");
    EXPECT_EQ(base.append("//").string(), "/a/b/");
}
