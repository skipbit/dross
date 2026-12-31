#include "dross/type/number.h"
#include "dross/type/timestamp.h"
#include "dross/type/timezone.h"

#include <gtest/gtest.h>

#include <clocale>
#include <locale>
#include <sstream>
#include <string>

namespace {

// Groups digits in threes and writes a comma for the decimal point, the way
// many locales do. Built here rather than looked up by name, so the tests do
// not depend on which locales the machine has installed.
class grouping_numpunct final : public std::numpunct<char> {
protected:
    [[nodiscard]] char do_decimal_point() const override
    {
        return ',';
    }

    [[nodiscard]] char do_thousands_sep() const override
    {
        return '.';
    }

    [[nodiscard]] std::string do_grouping() const override
    {
        return "\3";
    }
};

// Makes the grouping locale global for the test, and puts the old one back.
class scoped_grouping_locale final {
public:
    scoped_grouping_locale()
        : _previous{ std::locale::global(std::locale{ std::locale::classic(), new grouping_numpunct }) }
    {
    }

    ~scoped_grouping_locale()
    {
        std::locale::global(_previous);
    }

    scoped_grouping_locale(const scoped_grouping_locale&) = delete;
    scoped_grouping_locale(scoped_grouping_locale&&) = delete;
    scoped_grouping_locale& operator=(const scoped_grouping_locale&) = delete;
    scoped_grouping_locale& operator=(scoped_grouping_locale&&) = delete;

private:
    std::locale _previous;
};

// Makes a C locale with a decimal comma global for the test, when the
// machine has one, and puts the old one back.
class scoped_comma_locale final {
public:
    scoped_comma_locale()
        : _previous{ std::setlocale(LC_NUMERIC, nullptr) }
    {
        for (const char* name : { "de_DE.UTF-8", "fr_FR.UTF-8", "en_DK.UTF-8" }) {
            if (std::setlocale(LC_NUMERIC, name) != nullptr) {
                break;
            }
        }
    }

    ~scoped_comma_locale()
    {
        EXPECT_NE(std::setlocale(LC_NUMERIC, _previous.c_str()), nullptr);
    }

    scoped_comma_locale(const scoped_comma_locale&) = delete;
    scoped_comma_locale(scoped_comma_locale&&) = delete;
    scoped_comma_locale& operator=(const scoped_comma_locale&) = delete;
    scoped_comma_locale& operator=(scoped_comma_locale&&) = delete;

    [[nodiscard]] static bool in_effect()
    {
        return std::string{ std::localeconv()->decimal_point } == ",";
    }

private:
    std::string _previous;
};

}  // namespace

TEST(locale_independence_test, the_grouping_locale_groups_a_stream_it_reaches)
{
    // Control: without this, the tests below would pass for a locale that
    // never took effect.
    const scoped_grouping_locale grouping;
    std::ostringstream oss;
    oss << 1234.5;

    EXPECT_EQ(oss.str(), "1.234,5");
}

TEST(locale_independence_test, number_is_written_without_the_global_locale)
{
    const scoped_grouping_locale grouping;

    EXPECT_EQ(std::string(dross::number{ "1.5e3" }), "1500");
    EXPECT_EQ(std::string(dross::number{ "1.25e1" }), "12.5");
}

TEST(locale_independence_test, number_is_converted_without_the_global_locale)
{
    const scoped_comma_locale comma;
    if (! scoped_comma_locale::in_effect()) {
        GTEST_SKIP() << "no locale with a decimal comma is installed";
    }

    EXPECT_EQ(static_cast<double>(dross::number{ "-1.5" }), -1.5);
    EXPECT_EQ(static_cast<int>(dross::number{ "2.75" }), 3);
}

TEST(locale_independence_test, timestamp_is_written_without_the_global_locale)
{
    const scoped_grouping_locale grouping;
    const dross::timestamp afternoon{ 2024, 1, 21, 15, 30, 0 };
    const dross::timestamp midnight{ 2024, 1, 21, 0, 0, 0 };
    const dross::timestamp tokyo{ 2024, 1, 21, 15, 30, 0, dross::timezone::offset(9) };

    EXPECT_EQ(std::string(afternoon), "2024-01-21T15:30:00Z");
    EXPECT_EQ(std::string(midnight), "2024-01-21T00:00:00Z");
    EXPECT_EQ(std::string(afternoon.date()), "2024-01-21");
    EXPECT_EQ(std::string(afternoon.time()), "15:30:00");
    EXPECT_EQ(std::string(tokyo), "2024-01-21T15:30:00+09:00");
}
