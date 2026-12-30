#include <dross/type/timestamp.h>
#include <dross/type/timezone.h>

#include <algorithm>
#include <chrono>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <locale>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace dross {

namespace {

// The years 0 to 9999 that a timestamp stays within, as the first second and
// the one after the last.
constexpr std::chrono::sys_seconds kFirstSecond{ std::chrono::sys_days{ std::chrono::year{ 0 } / std::chrono::January / 1 } };
constexpr std::chrono::sys_seconds kEndSecond{ std::chrono::sys_days{ std::chrono::year{ 10000 } / std::chrono::January / 1 } };

// Compared in its own unit, since converting a duration with more seconds
// than std::chrono::seconds holds overflows.
template <typename Duration>
std::optional<std::chrono::seconds> in_seconds(Duration duration)
{
    if ((duration > std::chrono::duration_cast<Duration>(std::chrono::seconds::max()))
        || (duration < std::chrono::duration_cast<Duration>(std::chrono::seconds::min()))) {
        return std::nullopt;
    }
    return std::chrono::seconds(duration);
}

bool is_digit(const char c)
{
    return (c >= '0') && (c <= '9');
}

// Takes the fields of an ISO 8601 string from its start. Once one is not
// there, failed() stays true and what is returned means nothing.
class field_reader final {
public:
    explicit field_reader(const std::string_view text)
        : _rest{ text }
    {
    }

    void expect(const char c)
    {
        if (! _rest.starts_with(c)) {
            _failed = true;
            return;
        }
        _rest.remove_prefix(1);
    }

    // A number of exactly this many digits.
    int number(const std::size_t digits)
    {
        if ((_rest.size() < digits) || ! std::ranges::all_of(_rest.substr(0, digits), is_digit)) {
            _failed = true;
            return 0;
        }
        int result = 0;
        for (const char c : _rest.substr(0, digits)) {
            result = (result * 10) + (c - '0');
        }
        _rest.remove_prefix(digits);
        return result;
    }

    // A decimal point and the digits after it, of which those below a
    // nanosecond are dropped.
    std::chrono::nanoseconds fraction()
    {
        expect('.');
        const std::size_t length = std::min(_rest.find_first_not_of("0123456789"), _rest.size());
        if (length == 0) {
            _failed = true;
        }
        std::int64_t result = 0;
        for (std::size_t i = 0; i < 9; ++i) {
            result = (result * 10) + ((i < length) ? (_rest[i] - '0') : 0);
        }
        _rest.remove_prefix(length);
        return std::chrono::nanoseconds{ result };
    }

    [[nodiscard]] std::string_view rest() const noexcept
    {
        return _rest;
    }

    [[nodiscard]] bool failed() const noexcept
    {
        return _failed;
    }

private:
    std::string_view _rest;
    bool _failed{ false };
};

// The offset at the end of an ISO 8601 string: none, Z or +hh:mm, which is
// narrower than what timezone::from_string() takes.
std::optional<timezone> offset_from(const std::string_view text)
{
    if (text.empty()) {
        return timezone::utc();
    }
    if ((text != "Z") && ((text.size() != 6) || (text[3] != ':'))) {
        return std::nullopt;
    }
    return timezone::from_string(std::string{ text });
}

std::chrono::year_month_day year_month_day_of(int year, int month, int day)
{
    return { std::chrono::year{ year }, std::chrono::month{ static_cast<unsigned>(month) }, std::chrono::day{ static_cast<unsigned>(day) } };
}

using clock_duration = std::chrono::system_clock::duration;

// A sum whose terms have opposite signs can fit in the duration of the clock
// when its seconds alone do not, so a second moves from one term to the other.
// Within the range of the clock the seconds convert exactly, so how the
// subseconds convert decides how the sum rounds.
std::pair<std::chrono::seconds, std::chrono::nanoseconds> with_the_same_sign(std::chrono::seconds seconds, std::chrono::nanoseconds subseconds)
{
    if ((seconds < std::chrono::seconds{ 0 }) && (subseconds > std::chrono::nanoseconds{ 0 })) {
        seconds += std::chrono::seconds{ 1 };
        subseconds -= std::chrono::seconds{ 1 };
    } else if ((seconds > std::chrono::seconds{ 0 }) && (subseconds < std::chrono::nanoseconds{ 0 })) {
        seconds -= std::chrono::seconds{ 1 };
        subseconds += std::chrono::seconds{ 1 };
    }
    return { seconds, subseconds };
}

// The sum of seconds and subseconds of the same sign, or nullopt when the
// duration of the clock cannot hold it. Checked before converting, since
// the conversion overflows.
std::optional<clock_duration> in_clock_duration(std::chrono::seconds seconds, clock_duration subseconds)
{
    constexpr auto kMaxSeconds = std::chrono::duration_cast<std::chrono::seconds>(clock_duration::max());
    constexpr auto kMinSeconds = std::chrono::duration_cast<std::chrono::seconds>(clock_duration::min());
    if ((seconds > kMaxSeconds) || (seconds < kMinSeconds)) {
        return std::nullopt;
    }
    const auto whole = std::chrono::duration_cast<clock_duration>(seconds);
    if (((whole > clock_duration::zero()) && (subseconds > clock_duration::max() - whole))
        || ((whole < clock_duration::zero()) && (subseconds < clock_duration::min() - whole))) {
        return std::nullopt;
    }
    return whole + subseconds;
}

timestamp value_or_throw(std::optional<timestamp> result)
{
    if (! result) {
        throw std::out_of_range("timestamp arithmetic leaves the years 0 to 9999");
    }
    return *result;
}

// The year in four digits. A timestamp stays within the years 0 to 9999.
std::string year_digits(int year)
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::setfill('0') << std::setw(4) << year;
    return oss.str();
}

// Writes %Y and %F as the ISO 8601 form writes them, before std::put_time
// reads the rest of the format.
std::string expand_date_conversions(const std::string& format, const timestamp::date_part& date)
{
    std::string result;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if ((format[i] != '%') || (i + 1 == format.size())) {
            result += format[i];
            continue;
        }
        const char conversion = format[++i];
        if (conversion == 'Y') {
            result += year_digits(date.year());
        } else if (conversion == 'F') {
            result += static_cast<std::string>(date);
        } else {
            result += '%';
            result += conversion;
        }
    }
    return result;
}

}  // namespace

timestamp::date_part::date_part()
    : _ymd{ std::chrono::year{ 1970 }, std::chrono::month{ 1 }, std::chrono::day{ 1 } }
{
}

timestamp::date_part::date_part(const std::chrono::year_month_day& ymd)
    : _ymd(ymd)
{
}

int timestamp::date_part::year() const noexcept
{
    return static_cast<int>(_ymd.year());
}

int timestamp::date_part::month() const noexcept
{
    return static_cast<int>(static_cast<unsigned>(_ymd.month()));
}

int timestamp::date_part::day() const noexcept
{
    return static_cast<int>(static_cast<unsigned>(_ymd.day()));
}

timestamp::date_part::operator std::string() const
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << year_digits(year()) << "-" << std::setfill('0') << std::setw(2) << month() << "-" << std::setw(2) << day();
    return oss.str();
}

timestamp::date_part::operator std::chrono::year_month_day() const noexcept
{
    return _ymd;
}

std::strong_ordering timestamp::date_part::operator<=>(const date_part& other) const noexcept
{
    auto this_days = std::chrono::sys_days{ _ymd }.time_since_epoch();
    auto other_days = std::chrono::sys_days{ other._ymd }.time_since_epoch();
    return this_days <=> other_days;
}

bool timestamp::date_part::operator==(const date_part& other) const noexcept
{
    return _ymd == other._ymd;
}

timestamp::time_part::time_part()
    : _since_midnight(0)
{
}

timestamp::time_part::time_part(std::chrono::nanoseconds since_midnight)
    : _since_midnight(since_midnight)
{
}

int timestamp::time_part::hour() const noexcept
{
    return static_cast<int>(to_hh_mm_ss().hours().count());
}

int timestamp::time_part::minute() const noexcept
{
    return static_cast<int>(to_hh_mm_ss().minutes().count());
}

int timestamp::time_part::second() const noexcept
{
    return static_cast<int>(to_hh_mm_ss().seconds().count());
}

int timestamp::time_part::total_seconds() const noexcept
{
    return static_cast<int>(std::chrono::floor<std::chrono::seconds>(_since_midnight).count());
}

timestamp::time_part::operator std::string() const
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::setfill('0') << std::setw(2) << hour() << ":" << std::setw(2) << minute() << ":" << std::setw(2) << second();
    return oss.str();
}

std::chrono::hh_mm_ss<std::chrono::nanoseconds> timestamp::time_part::to_hh_mm_ss() const noexcept
{
    return std::chrono::hh_mm_ss{ _since_midnight };
}

std::strong_ordering timestamp::time_part::operator<=>(const time_part& other) const noexcept
{
    return _since_midnight <=> other._since_midnight;
}

bool timestamp::time_part::operator==(const time_part& other) const noexcept
{
    return _since_midnight == other._since_midnight;
}

timestamp timestamp::now()
{
    return { std::chrono::system_clock::now() };
}

timestamp::timestamp()
    : _timezone(dross::timezone::utc())
{
}

timestamp::timestamp(const std::chrono::system_clock::time_point& tp) noexcept
    : timestamp()
{
    if (auto converted = from_time_point(tp)) {
        *this = *converted;
    } else if (std::chrono::floor<std::chrono::seconds>(tp) < kFirstSecond) {
        // The nearer end keeps a time point used as a limit, such as
        // time_point::max() for a deadline that never comes, on its side of others.
        set_local(kFirstSecond, std::chrono::nanoseconds{ 0 });
    } else {
        set_local(kEndSecond - std::chrono::seconds{ 1 }, std::chrono::nanoseconds{ 999'999'999 });
    }
}

timestamp::timestamp(const std::string& iso8601_str)
    : timestamp(from_string(iso8601_str).value_or(timestamp{}))
{
}

timestamp::timestamp(const char* iso8601_str)
    : timestamp(std::string(iso8601_str))
{
}

timestamp::timestamp(int year, int month, int day, int hour, int minute, int second)
    : timestamp(from_components(year, month, day, hour, minute, second).value_or(timestamp{}))
{
}

timestamp::timestamp(int year, int month, int day, int hour, int minute, int second, const dross::timezone& tz)
    : timestamp(from_components(year, month, day, hour, minute, second, tz).value_or(timestamp{}))
{
}

std::optional<timestamp> timestamp::from_string(const std::string& iso8601_str)
{
    // Support formats:
    // - 2024-01-21T15:30:00+09:00 (offset timestamp)
    // - 2024-01-21T15:30:00Z (UTC timestamp)
    // - 2024-01-21T15:30:00 (no offset, read as UTC)
    // - 2024-01-21 (date only, read as midnight UTC)
    field_reader fields{ iso8601_str };
    const int year = fields.number(4);
    fields.expect('-');
    const int month = fields.number(2);
    fields.expect('-');
    const int day = fields.number(2);
    int hour = 0;
    int minute = 0;
    int second = 0;
    std::chrono::nanoseconds subseconds{ 0 };
    if (! fields.rest().empty()) {
        fields.expect('T');
        hour = fields.number(2);
        fields.expect(':');
        minute = fields.number(2);
        fields.expect(':');
        second = fields.number(2);
        if (fields.rest().starts_with('.')) {
            subseconds = fields.fraction();
        }
    }
    const auto tz = offset_from(fields.rest());
    if (fields.failed() || ! tz) {
        return std::nullopt;
    }

    auto result = from_components(year, month, day, hour, minute, second, *tz);
    if (result) {
        result->_time._since_midnight += subseconds;
    }
    return result;
}

std::optional<timestamp> timestamp::from_time_point(const std::chrono::system_clock::time_point& tp) noexcept
{
    // Truncated and then borrowed from, since the floor of the earliest time
    // points does not fit in the duration of the clock.
    const auto since_epoch = tp.time_since_epoch();
    auto whole = std::chrono::duration_cast<std::chrono::seconds>(since_epoch);
    auto fraction = since_epoch - whole;
    if (fraction < std::chrono::seconds{ 0 }) {
        whole -= std::chrono::seconds{ 1 };
        fraction += std::chrono::seconds{ 1 };
    }

    // Compared as seconds: std::chrono::year holds 16 bits, so a year far
    // outside the range can wrap around to one inside it.
    const std::chrono::sys_seconds seconds{ whole };
    if ((seconds < kFirstSecond) || (seconds >= kEndSecond)) {
        return std::nullopt;
    }

    timestamp result;
    result.set_local(seconds, std::chrono::duration_cast<std::chrono::nanoseconds>(fraction));
    return result;
}

std::optional<timestamp> timestamp::from_components(int year, int month, int day, int hour, int minute, int second, const dross::timezone& tz)
{
    if ((year < 0) || (year > 9999) || (month < 1) || (month > 12) || (day < 1) || (day > 31)) {
        return std::nullopt;
    }
    if ((hour < 0) || (hour > 23) || (minute < 0) || (minute > 59) || (second < 0) || (second > 59)) {
        return std::nullopt;
    }

    const auto ymd = year_month_day_of(year, month, day);
    if (! ymd.ok()) {
        return std::nullopt;
    }
    timestamp result;
    result._date = date_part{ ymd };
    result._time = time_part{ std::chrono::hours{ hour } + std::chrono::minutes{ minute } + std::chrono::seconds{ second } };
    result._timezone = tz;
    return result;
}

std::chrono::sys_seconds timestamp::local_seconds() const noexcept
{
    return std::chrono::sys_days{ _date._ymd } + std::chrono::floor<std::chrono::seconds>(_time._since_midnight);
}

std::chrono::nanoseconds timestamp::subseconds() const noexcept
{
    return _time._since_midnight - std::chrono::floor<std::chrono::seconds>(_time._since_midnight);
}

std::pair<std::chrono::sys_seconds, std::chrono::nanoseconds> timestamp::instant() const noexcept
{
    return { local_seconds() - _timezone.offset(), subseconds() };
}

void timestamp::set_local(std::chrono::sys_seconds local, std::chrono::nanoseconds fraction)
{
    const auto days = std::chrono::floor<std::chrono::days>(local);
    _date = date_part{ std::chrono::year_month_day{ days } };
    _time = time_part{ local - days + fraction };
}

std::optional<std::chrono::system_clock::time_point> timestamp::to_time_point() const noexcept
{
    auto [floor_seconds, fraction] = instant();
    auto [seconds, subseconds] = with_the_same_sign(floor_seconds.time_since_epoch(), fraction);
    const auto since_epoch = in_clock_duration(seconds, std::chrono::floor<clock_duration>(subseconds));
    if (! since_epoch) {
        return std::nullopt;
    }
    return std::chrono::system_clock::time_point{ *since_epoch };
}

timestamp::operator std::chrono::system_clock::time_point() const noexcept
{
    if (const auto tp = to_time_point()) {
        return *tp;
    }
    return (instant().first < std::chrono::sys_seconds{}) ? std::chrono::system_clock::time_point::min()
                                                          : std::chrono::system_clock::time_point::max();
}

timestamp::operator std::string() const
{
    return format(format_type::iso8601);
}

std::strong_ordering timestamp::operator<=>(const timestamp& other) const
{
    return instant() <=> other.instant();
}

bool timestamp::operator==(const timestamp& other) const
{
    return instant() == other.instant();
}

std::optional<std::chrono::system_clock::duration> timestamp::duration_since(const timestamp& other) const noexcept
{
    auto [seconds, subseconds] = instant();
    auto [other_seconds, other_subseconds] = other.instant();
    auto [whole, rest] = with_the_same_sign(seconds - other_seconds, subseconds - other_subseconds);
    return in_clock_duration(whole, std::chrono::duration_cast<clock_duration>(rest));
}

std::chrono::system_clock::duration timestamp::operator-(const timestamp& other) const noexcept
{
    if (const auto duration = duration_since(other)) {
        return *duration;
    }
    return (instant() < other.instant()) ? clock_duration::min() : clock_duration::max();
}

timestamp timestamp::operator+(const std::chrono::minutes& duration) const
{
    const auto seconds = in_seconds(duration);
    return value_or_throw(seconds ? add(*seconds) : std::nullopt);
}

timestamp timestamp::operator-(const std::chrono::minutes& duration) const
{
    const auto seconds = in_seconds(duration);
    return value_or_throw(seconds ? subtract(*seconds) : std::nullopt);
}

timestamp timestamp::operator+(const std::chrono::hours& duration) const
{
    const auto seconds = in_seconds(duration);
    return value_or_throw(seconds ? add(*seconds) : std::nullopt);
}

timestamp timestamp::operator-(const std::chrono::hours& duration) const
{
    const auto seconds = in_seconds(duration);
    return value_or_throw(seconds ? subtract(*seconds) : std::nullopt);
}

timestamp timestamp::operator+(const std::chrono::seconds& duration) const
{
    return value_or_throw(add(duration));
}

timestamp timestamp::operator-(const std::chrono::seconds& duration) const
{
    return value_or_throw(subtract(duration));
}

std::optional<timestamp> timestamp::add(std::chrono::seconds duration) const
{
    // Compared as distances from here, which cannot overflow, before adding.
    const auto local = local_seconds();
    if ((duration < kFirstSecond - local) || (duration >= kEndSecond - local)) {
        return std::nullopt;
    }

    timestamp result(*this);
    result.set_local(local + duration, subseconds());
    return result;
}

std::optional<timestamp> timestamp::subtract(std::chrono::seconds duration) const
{
    // The one duration whose negation overflows is far outside the range.
    if (duration == std::chrono::seconds::min()) {
        return std::nullopt;
    }
    return add(-duration);
}

std::string timestamp::format(format_type fmt) const
{
    switch (fmt) {
    case format_type::iso8601:
    case format_type::rfc3339:
        return format_iso8601();
    }
    return format_iso8601();
}

std::string timestamp::format(const std::string& custom_format) const
{
    auto time_c = static_cast<std::time_t>(local_seconds().time_since_epoch().count());
    // gmtime_r rather than std::gmtime, whose result is shared by every thread.
    std::tm tm{};
    if (::gmtime_r(&time_c, &tm) == nullptr) {
        return "";
    }

    const std::string expanded = expand_date_conversions(custom_format, _date);
    std::ostringstream oss;
    oss << std::put_time(&tm, expanded.c_str());
    return oss.str();
}

const timestamp::date_part& timestamp::date() const noexcept
{
    return _date;
}

const timestamp::time_part& timestamp::time() const noexcept
{
    return _time;
}

const dross::timezone& timestamp::timezone() const noexcept
{
    return _timezone;
}

std::string timestamp::format_iso8601() const
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    oss << static_cast<std::string>(_date) << "T" << std::setfill('0') << std::setw(2) << _time.hour() << ":" << std::setw(2) << _time.minute() << ":" << std::setw(2)
        << _time.second();

    if (auto fraction = subseconds().count(); fraction != 0) {
        std::string digits = std::to_string(fraction);
        digits.insert(0, 9 - digits.size(), '0');
        digits.erase(digits.find_last_not_of('0') + 1);
        oss << "." << digits;
    }

    oss << _timezone.format();

    return oss.str();
}

std::ostream& operator<<(std::ostream& os, const timestamp& ts)
{
    return os << static_cast<std::string>(ts);
}

}  // namespace dross
