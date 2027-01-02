Type System
===========

The dross type system provides dynamic typing with strong value semantics. The
core types use the Pimpl idiom for ABI stability and provide consistent
interfaces; ``error`` wraps a ``std::error_code`` directly, and ``timestamp``
and ``timezone`` hold their values directly.

Core Types
----------

value
~~~~~

.. doxygenclass:: dross::value
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``value`` class is the central polymorphic type that can hold any supported type:

.. code-block:: cpp

    #include <iostream>

    #include <dross/type/array.h>
    #include <dross/type/timezone.h>
    #include <dross/type/value.h>

    dross::value v1 = 42;                       // Holds a number
    dross::value v2 = "hello";                  // Holds a string
    dross::value v3 = dross::array{};           // Holds an array
    dross::value v4 = dross::boolean{true};     // Holds a boolean
    dross::value v5 = dross::timestamp{2024, 1, 21, 15, 30, 0,
                                       dross::timezone::offset(9)};  // Holds a timestamp

    // A bare `true` would select the arithmetic constructor and end up as a
    // number, so the boolean above is wrapped explicitly.

    // as<T>() gives the T, or an error when the value holds something else
    if (const auto num = v1.as<dross::number>()) {
        std::cout << *num << std::endl;  // number has operator<<
    }

    if (const auto ts = v5.as<dross::timestamp>()) {
        std::cout << "Meeting time: " << *ts << std::endl;
    }

boolean
~~~~~~~

.. doxygenclass:: dross::boolean
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``boolean`` class provides type-safe boolean operations:

.. code-block:: cpp

    #include <iostream>
    #include <string>

    #include <dross/type/boolean.h>

    dross::boolean flag{true};
    dross::boolean enabled{"true"};  // From string
    dross::boolean active{1};        // From integer

    // Seamless string conversion
    std::string status = flag;       // "true"
    std::cout << status << std::endl;

    // Direct output
    std::cout << flag << " " << enabled << " " << active << std::endl;

number
~~~~~~

.. doxygenclass:: dross::number
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``number`` class provides arbitrary precision numeric values. Addition,
subtraction and multiplication are exact, and so is a quotient that terminates
within 4096 digits; any other quotient keeps 34 significant digits, and the
digits after them are truncated:

.. code-block:: cpp

    #include <iostream>
    #include <string>

    #include <dross/type/number.h>

    dross::number n1(42);
    dross::number n2("3.14159265358979323846");
    dross::number n3 = n1 + n2;

    // Seamless string conversion
    std::string result = n3;           // Direct conversion
    std::cout << result << std::endl;  // Via std::string
    std::cout << n3 << std::endl;      // Direct output

string
~~~~~~

.. doxygenclass:: dross::string
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``string`` class holds text as UTF-8 bytes; its length and comparison
operations work on those bytes:

.. code-block:: cpp

    #include <iostream>
    #include <string>

    #include <dross/type/string.h>

    dross::string s1("Hello");
    dross::string s2(" World");

    // Concatenation is in place; there is no operator+
    s1 += s2;

    // The buffer is UTF-8 and length() reports its size in bytes, so this is
    // 11 only because the content is ASCII
    std::cout << s1.length() << std::endl;  // 11

    // Seamless conversion to std::string, which is what streams accept
    std::string result = s1;                // "Hello World"
    std::cout << result << std::endl;

timestamp
~~~~~~~~~

.. doxygenclass:: dross::timestamp
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``timestamp`` class provides comprehensive date and time handling with timezone support:

.. code-block:: cpp

    #include <chrono>
    #include <iostream>
    #include <optional>
    #include <string>

    #include <dross/type/timestamp.h>
    #include <dross/type/timezone.h>

    // Construction from components, with a timezone object
    dross::timestamp meeting{2024, 1, 21, 15, 30, 0, dross::timezone::offset(9)}; // +09:00
    dross::timestamp utc_meeting{2024, 1, 21, 6, 30, 0, dross::timezone::utc()}; // UTC

    // Date-only timestamps (time defaults to 00:00:00, timezone to UTC)
    dross::timestamp birthday{1990, 12, 25};

    // Construction from ISO 8601 strings. Each of these compares equal to the
    // component-built timestamp above it.
    dross::timestamp offset_time{"2024-01-21T15:30:00+09:00"};
    dross::timestamp utc_time{"2024-01-21T06:30:00Z"};
    dross::timestamp date_only{"1990-12-25"};
    std::cout << (offset_time == meeting) << " " << (utc_time == utc_meeting)
              << " " << (date_only == birthday) << std::endl;  // 1 1 1

    // Current time
    dross::timestamp now = dross::timestamp::now();

    // Duration arithmetic
    auto tomorrow = now + std::chrono::hours(24);
    auto next_week = now + std::chrono::hours(24 * 7);
    std::cout << tomorrow << " " << next_week << std::endl;

    // Conversion to std::chrono, reporting what system_clock cannot hold.
    // Where it counts nanoseconds, it reaches the years 1677 to 2262.
    std::optional<std::chrono::system_clock::time_point> tp = meeting.to_time_point();
    std::optional<std::chrono::system_clock::duration> since = now.duration_since(meeting);
    std::cout << tp.has_value() << " " << since.has_value() << std::endl;  // 1 1

    // Formatting
    std::string iso_str = meeting.format();  // ISO 8601 format
    std::string custom = meeting.format("%Y-%m-%d %H:%M");
    std::cout << iso_str << " / " << custom << std::endl;

    // Component access (always present)
    const auto& date_part = meeting.date();
    int year = date_part.year();
    int month = date_part.month();
    int day = date_part.day();

    const auto& time_part = meeting.time(); // Always present (default 00:00:00)
    int hour = time_part.hour();
    int minute = time_part.minute();
    int second = time_part.second();

    std::cout << year << "/" << month << "/" << day << " "
              << hour << ":" << minute << ":" << second << std::endl;

    const auto& tz = meeting.timezone(); // Always present (default UTC)
    auto offset_minutes = tz.offset(); // Returns std::chrono::minutes
    std::cout << offset_minutes.count() << " minutes" << std::endl;

    // Timezone operations
    if (meeting.timezone().is_utc()) {
        std::cout << "Meeting is in UTC" << std::endl;
    }
    std::cout << "Timezone offset: " << meeting.timezone().format() << std::endl;

    // Seamless string conversion
    std::string meeting_str = meeting;       // "2024-01-21T15:30:00+09:00"
    std::cout << meeting_str << std::endl;
    std::cout << utc_meeting << " " << birthday << std::endl;  // Direct output

timezone
~~~~~~~~

.. doxygenclass:: dross::timezone
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``timezone`` class provides type-safe timezone representation with modern chrono integration:

.. code-block:: cpp

    #include <chrono>
    #include <iostream>
    #include <string>

    #include <dross/type/timezone.h>

    // Factory methods for common timezones
    auto utc = dross::timezone::utc();           // UTC (+00:00)
    auto jst = dross::timezone::offset(9);       // Japan Standard Time (+09:00)
    auto pdt = dross::timezone::offset(-7, 0);   // Pacific Daylight Time (-07:00)
    auto ist = dross::timezone::offset(5, 30);   // India Standard Time (+05:30)

    // Chrono-based factory method for type safety
    auto cet = dross::timezone::offset(std::chrono::minutes(60)); // Central European Time (+01:00)
    auto jst_chrono = dross::timezone::offset(std::chrono::minutes(540)); // +09:00
    std::cout << pdt << " " << ist << " " << cet << " " << jst_chrono << std::endl;

    // Parse from ISO 8601 strings (returns optional for error handling)
    if (auto parsed_utc = dross::timezone::from_string("Z")) {
        std::cout << "Parsed UTC: " << parsed_utc->format() << std::endl;
    }
    if (auto parsed_offset = dross::timezone::from_string("+09:00")) {
        std::cout << "Parsed offset: " << parsed_offset->format() << std::endl;
    }

    // Invalid strings return nullopt
    auto invalid = dross::timezone::from_string("invalid");
    if (!invalid) {
        std::cout << "Failed to parse invalid timezone string" << std::endl;
    }

    // Timezone operations
    if (jst.is_utc()) {
        std::cout << "This is UTC" << std::endl;
    }

    // Get offset as std::chrono::minutes for type safety
    auto minutes = jst.offset(); // std::chrono::minutes (540 minutes)
    std::cout << "Offset: " << minutes.count() << " minutes" << std::endl;

    // Formatting and string conversion
    std::string utc_str = utc.format();     // "Z"
    std::string jst_str = jst.format();     // "+09:00"
    std::cout << utc_str << " " << jst_str << std::endl;

    // Implicit string conversion
    std::string tz_string = jst;            // "+09:00"
    std::cout << "Timezone: " << tz_string << " " << jst << std::endl;

array
~~~~~

.. doxygenclass:: dross::array
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``array`` class provides a dynamic array of values:

.. code-block:: cpp

    #include <iostream>
    #include <string>

    #include <dross/type/array.h>
    #include <dross/type/value.h>

    dross::array arr;
    arr.append(42);
    arr.append("hello");
    arr.append(dross::array{1, 2, 3});

    std::cout << "Length: " << arr.length() << std::endl;  // 3

    // Range-based for loop. value itself has no operator<<, so dispatch on
    // the contained type and print that.
    for (const auto& val : arr) {
        if (const auto* number = val.get_if<dross::number>()) {
            std::cout << *number << std::endl;
        } else if (const auto* text = val.get_if<dross::string>()) {
            std::cout << std::string(*text) << std::endl;
        } else if (const auto* items = val.get_if<dross::array>()) {
            std::cout << "array of " << items->length() << std::endl;
        }
    }

dictionary
~~~~~~~~~~

.. doxygenclass:: dross::dictionary
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``dictionary`` class provides key-value storage, and keeps its entries in
the order their keys were added:

.. code-block:: cpp

    #include <iostream>
    #include <string>

    #include <dross/type/dictionary.h>
    #include <dross/type/value.h>

    dross::dictionary dict;

    // A literal on the right-hand side is held as its dross type:
    // `dict["age"] = 30;` holds a number and `dict["active"] = true;` a boolean.
    dict["name"] = dross::string("John Doe");
    dict["age"] = dross::number(30);
    dict["active"] = dross::boolean(true);

    std::cout << "Size: " << dict.size() << std::endl;  // 3

    // operator[] adds a null value for a missing key. value_for() does not:
    // it throws std::out_of_range, so ask contains() first when unsure.
    if (dict.contains("name")) {
        if (const auto name = dict.value_for("name").as<std::string>()) {
            std::cout << "Name: " << *name << std::endl;
        }
    }

data
~~~~

.. doxygenclass:: dross::data
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``data`` class provides raw byte storage:

.. code-block:: cpp

    #include <cstdint>
    #include <iostream>
    #include <vector>

    #include <dross/type/data.h>

    std::vector<uint8_t> bytes = {0x48, 0x65, 0x6C, 0x6C, 0x6F};
    dross::data d(bytes);

    std::cout << "Size: " << d.size() << " bytes" << std::endl;

error
~~~~~

.. doxygenclass:: dross::error
   :project: dross
   :members:
   :protected-members:
   :undoc-members:

The ``error`` class provides structured error information:

.. code-block:: cpp

    #include <iostream>
    #include <system_error>

    #include <dross/type/error.h>

    // error wraps a std::error_code: a numeric value plus its category.
    // A std::errc is stored in generic_category().
    dross::error err{std::errc::invalid_argument};

    std::cout << "Domain: " << err.domain() << std::endl;
    std::cout << "Code: " << err.code() << std::endl;
    std::cout << "Error: " << err.message() << std::endl;

    // A detail says what failed and where. message() adds it after the
    // message of the code, and comparisons ignore it.
    dross::error parse_err{std::errc::invalid_argument, "line 2, column 3: Expected '='"};
    std::cout << "Detail: " << parse_err.detail() << std::endl;
    std::cout << "Error: " << parse_err.message() << std::endl;

Type Concepts
-------------

The type system uses C++20 concepts to constrain template parameters:

.. doxygenconcept:: dross::number_type
   :project: dross

.. doxygenconcept:: dross::string_type
   :project: dross

.. doxygenconcept:: dross::error_enum_type
   :project: dross

.. doxygenconcept:: dross::container_type
   :project: dross

.. doxygenconcept:: dross::value_convertible_type
   :project: dross

Type Conversion
---------------

``boolean``, ``number``, ``string``, ``data``, ``timestamp`` and ``timezone``
convert to ``std::string`` in two ways:

- **Implicit conversion**: ``std::string s = type_instance;``
- **STL-style function**: ``std::string s = to_string(type_instance);`` —
  declared in ``<dross/type.h>``, not in the individual type headers

Stream output is provided for ``boolean``, ``number``, ``data``, ``timestamp``,
``timezone`` and ``error``. ``string`` and ``value`` have no ``operator<<``:
convert a ``string`` to ``std::string`` first, and unwrap a ``value`` before
printing it. An ``error`` writes ``domain:code``, followed by ``": "`` and the
detail when there is one.

``value`` is inspected and unwrapped with member templates:

- ``is<T>()`` - Check whether the value currently holds type ``T``
- ``as<T>()`` - Convert the value to ``T``, given as a
  ``std::expected<T, dross::error>``. ``T`` is a type a ``value`` holds or
  any other that has a conversion, such as ``int``, ``std::string`` or
  ``std::vector<int>``. It fails when the value holds another type or is
  null. It copies what is held
- ``get_if<T>()`` - Read the held ``T`` without copying it: a pointer to
  it, or ``nullptr`` when the value holds another type. The pointer stays
  valid until the value is assigned to or destroyed, and a temporary value
  is refused

A ``value`` that holds an ``array`` or a ``dictionary`` is read with
``[]``, or with the named ``value_at()`` for an index and ``value_for()``
for a key. What is not there reads as a null ``value``, and so does any
part of it, so one check at the end covers the whole path:

.. code-block:: cpp

    #include <iostream>

    #include <dross/type.h>

    dross::dictionary server;
    server["ports"] = dross::array{8001, 8002};
    server["debug"] = false;

    dross::dictionary root;
    root["server"] = server;
    const dross::value config = root;

    if (const auto port = config["server"]["ports"][0].as<int>()) {
        std::cout << "Port: " << *port << std::endl;
    }

    // A default for what is missing or holds another type
    const int retries = config["server"]["retries"].as<int>().value_or(3);

    // The result is true when there is a bool, whatever that bool is, so
    // take the bool out of it before testing it
    const bool debug = config["server"]["debug"].as<bool>().value_or(false);

Reading a ``value`` this way never adds an entry, unlike ``[]`` of a
``dictionary``. A temporary ``value`` is refused, as what is read belongs to
it.

Example:

.. code-block:: cpp

    // Multiple string conversion approaches
    dross::boolean flag{true};
    dross::number n{42};
    dross::string text{"hello"};
    dross::timestamp meeting{2024, 1, 21, 15, 30, 0, dross::timezone::offset(9)}; // +09:00

    // 1. Implicit conversion to std::string
    std::string flag_str = flag;      // "true"
    std::string num_str = n;          // "42"
    std::string text_str = text;      // "hello"
    std::string timestamp_str = meeting; // "2024-01-21T15:30:00+09:00"

    // 2. STL-style explicit conversion
    using dross::to_string;
    auto flag_string = to_string(flag);      // "true"
    auto num_string = to_string(n);          // "42"
    auto text_string = to_string(text);      // "hello"
    auto timestamp_string = to_string(meeting); // "2024-01-21T15:30:00+09:00"

    // 3. Direct stream output. string has no operator<<, so it reaches the
    //    stream through its std::string conversion (text_str above).
    std::cout << flag << " " << n << " " << text_str << " " << meeting << std::endl;

    // Value type conversion
    dross::value v = 42;
    if (const auto num = v.as<dross::number>()) {
        std::string s = to_string(*num);  // STL-style conversion
    }

    // Timestamp in value
    dross::value ts_value = dross::timestamp::now();
    if (const auto ts = ts_value.as<dross::timestamp>()) {
        std::cout << "Current time: " << ts->format("%Y-%m-%d %H:%M:%S") << std::endl;
    }

Converting Types to and from value
----------------------------------

``value_traits<T>`` says how a ``T`` becomes a ``value`` and comes back from
one. A type is given a conversion by specializing it in namespace ``dross``
with two static functions. ``to_value()`` always succeeds; ``from_value()``
returns a ``std::expected``, since a value received from elsewhere can have
any shape:

.. code-block:: cpp
    :class: example-namespace-scope

    struct point {
        int x;
        int y;
    };

    template <>
    struct dross::value_traits<point> {
        static dross::value to_value(const point& p)
        {
            dross::dictionary d;
            d["x"] = p.x;
            d["y"] = p.y;
            return d;
        }

        static std::expected<point, dross::error> from_value(const dross::value& v)
        {
            const auto x = v["x"].as<int>();
            const auto y = v["y"].as<int>();
            if (! x || ! y) {
                return std::unexpected(! x ? x.error() : y.error());
            }
            return point{ *x, *y };
        }
    };

dross gives a conversion to ``value`` itself and the kinds it holds, to
``bool``, integer and floating-point types, to ``std::string``, and to
``std::vector``, ``std::optional``, and ``std::map`` and
``std::unordered_map`` keyed by ``std::string``, of any type that has one.
The keys of a ``std::unordered_map`` are added in sorted order.
Character types have none. The conversions dross gives report a failure as
a ``value_errc``, in the category named ``dross.value``:

- ``kind_mismatch`` - The value holds another kind, or is null
- ``out_of_range`` - The number does not fit the type, or has a fraction or
  is NaN where an integer is wanted

``value_convertible_type<T>`` tells at compile time whether ``T`` has a
conversion.

Comparison Operations
---------------------

``boolean``, ``number``, ``data``, ``timestamp``, ``timezone`` and ``error``
provide three-way comparison (the spaceship operator). ``value``, ``string``,
``array`` and ``dictionary`` provide only ``==`` and ``!=``.

.. code-block:: cpp

    dross::number n1 = 42;
    dross::number n2 = 43;

    if (n1 < n2) {
        std::cout << "n1 is less than n2" << std::endl;
    }

    auto ordering = n1 <=> n2;  // std::weak_ordering

    // value is only equality-comparable
    dross::value v1 = 42;
    dross::value v2 = 43;

    if (v1 != v2) {
        std::cout << "v1 and v2 hold different values" << std::endl;
    }

Error Handling
--------------

Type operations that may fail use ``std::optional`` or ``std::expected``:

.. code-block:: cpp

    void process(const std::string& text);
    dross::data toml_input{"title = \"Example\""};

    // Returns std::optional<timezone>
    if (auto tz = dross::timezone::from_string("+09:00")) {
        process(tz->format());
    }

    // Error handling with expected
    auto result = dross::toml::deserialize(toml_input);
    if (!result) {
        std::cerr << "Parse error: " << result.error().message() << std::endl;
    }
