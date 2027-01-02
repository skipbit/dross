# dross Coding Style Guide

## Design Goals

The library works toward these goals. They guide design decisions, but they are not yet met, so the README does not list them as features.

*   **Memory Safety:** No use after free, out-of-bounds access or leak through the public API. The sanitizer builds check toward this.
*   **No Cost for What Is Not Used:** A feature adds no cost to code that does not use it. The allocation and indirection of the `Pimpl` idiom are the accepted exception, traded for ABI stability (see 4. Coding Style).
*   **Comprehensive Building Blocks:** The library grows toward the building blocks an application needs, as the README's Roadmap lists.

## 1. General

*   **Language:** Use C++23.
*   **File Encoding:** UTF-8.
*   **File Extensions:** Use `.h` for header files and `.cpp` for implementation files.
*   **Include Guards:** Use `#pragma once`.
*   **Dependencies:** Limit dependencies to the standard library and dross itself. External library dependencies are only permitted when implemented as wrappers.

## 2. Naming Conventions

*   **Namespace:** Use `dross`. All lowercase.
*   **Class/Struct Names:** Use `lower_snake_case`. (e.g., `class my_class;`)
*   **Enumerations:** Use `lower_snake_case` for the type and its enumerators. (e.g., `enum class my_kind { first_kind };`)
*   **Type Aliases:** Use `lower_snake_case`. (e.g., `using my_handler = std::function<void()>;`)
*   **Function/Method Names:** Use `lower_snake_case`. (e.g., `void my_function();`)
*   **Variable Names:** Use `lower_snake_case`. (e.g., `int my_variable;`)
*   **Private Member Variables:** Use `snake_case` beginning with `_` (underscore). (e.g., `int _my_member;`)
*   **Concepts:** Use `snake_case` with `_type` suffix. (e.g., `template <typename T> concept my_concept_type = ...`)
*   **Template Parameters:** Use `CamelCase`. (e.g., `template <typename T, typename Callback>`)
*   **Constants:** Use `CamelCase` beginning with `k` for a `constexpr`, namespace-scope or `static` constant. (e.g., `constexpr int kMyConstant = 10;`) A `const` local variable is named as any variable.
*   **Macros:** Avoid using macros for constants or operations with side effects.

## 3. Formatting

`.clang-format` holds the layout. `scripts/tools.sh format` applies it with the clang-format release the pull request checks use, and `scripts/tools.sh format-check` runs that check; both need Docker.

`.clang-tidy` holds the analysis, the naming in section 2 included. `scripts/tools.sh lint` runs it, with the clang-tidy release the pull request checks use, over the sources in `src/` and `test/`; it needs Docker too, and any finding fails it. `test/.clang-tidy` turns off the checks a test breaks on purpose. The sources in `src/` only macOS compiles are left to `scripts/tools.sh lint-macos`, which runs on macOS with the clang-tidy on `PATH`.

*   **Indentation:** Use 4 spaces.
    *  Do not indent class or function definitions within namespaces.
*   **Empty Lines:** Empty lines must not contain any whitespace or indentation characters. Keep them completely empty.
*   **Braces (`{}`):**
    *   Place opening braces for classes and control structures on the same line; place opening braces for functions on a new line.
    ```cpp
    namespace dross {
    class MyClass {
    public:
        void my_function()
        {
            if (condition) {
                // ...
            }
        }
    };
    }
    ```
    *  For lambda expressions, place the opening brace on the same line and the closing brace on a new line.
*   **Member Initialization Lists:** For constructors with member initialization lists:
    *   Place the colon (`:`) on a new line after the constructor declaration.
    *   Indent the colon and initialization list with 4 spaces.
    *   Place the opening brace (`{`) on a new line after the initialization list.
    ```cpp
    // Correct
    MyClass::MyClass(int value)
        : _member(value), _store(std::make_unique<storage>())
    {
        // constructor body
    }

    // Incorrect
    MyClass::MyClass(int value) : _member(value), _store(std::make_unique<storage>()) {
        // constructor body
    }
    ```
*   **Declaration and Implementation:** Separate header files and source files. As a principle, header files should contain only declarations whenever possible, with all implementations (including `= default;`, `= delete;`, and function bodies) written in .cpp files. Exceptions are made only for special cases such as templates and iterator definitions required for range-based for loops. Header files should contain only class and function declarations.
*   **Line Length:** Aim for 140 characters. There is no hard limit: `.clang-format` sets no `ColumnLimit`, so clang-format never rewraps a line to fit a width and most breaks placed on purpose are kept. Go past 140 where breaking would hurt readability.
*   **Reference and Pointer Positioning:** Position reference (`&`) and pointer (`*`) symbols close to the variable name, with a space after the type.
    ```cpp
    // Correct
    void function(const Type& parameter);
    Type& get_reference();
    Type* get_pointer();

    // Incorrect
    void function(const Type &parameter);
    Type &get_reference();
    Type *get_pointer();
    ```
*   **Blank Lines:**
    *   Insert one blank line between logical code blocks.
    *   Insert two blank lines between class and function definitions.

## 4. Coding Style

*   **`Pimpl` Idiom:** To maintain ABI stability, actively use the `Pimpl` (Pointer to implementation) idiom for classes in public headers. Hide internal implementation in private classes named `storage` or `impl`.
    *   A small value type that programs make many of may hold its members directly, to save the allocation. `timestamp` and `number` do. Changing the size of such a class breaks the ABI.
*   **Error Handling:**
    *   Do not use exceptions.
    *   For operations that may fail, return `std::optional` or `std::expected`.
    *   Represent error information using the `dross::error` class.
    *   **Misuse:** A call that breaks what the documentation requires of its caller, such as reading an `observable` from a thread that does not own it, is a bug in the caller, not a failure to report. The library writes one line to standard error naming the function and the rule that was broken, then calls `std::terminate()`, so a program can act before it ends by setting a handler with `std::set_terminate()`. In the library, `stop_for_misuse()` in `src/misuse.h` does both. This happens in every build, so a bug found in testing is not left to undefined behaviour in a release.
    *   **Failure:** What the caller cannot rule out in advance, such as bad input, a missing file or a stopped queue, is returned as `std::optional` or `std::expected`, as above.
*   **`const` Usage:**
    *   Apply `const` to variables and parameters that are not modified.
    *   Apply `const` to methods that do not modify member variables.
    *   Use `constexpr` whenever possible to define compile-time constants.
*   **`noexcept` Usage:** Apply `noexcept` to functions that are guaranteed not to throw exceptions.
*   **Attributes:**
    *   Mark `[[nodiscard]]` a function whose result it is a mistake to drop: one that reports failure (`std::expected`, or a `bool` telling success), one that returns what it made (such as `create()`), and a query with no side effect.
    *   Mark an unused variable or parameter `[[maybe_unused]]` rather than casting it to `void`.
    *   Drop a result on purpose with `std::ignore = f();` (from `<tuple>`) rather than a cast to `void`.
    *   Use the other standard attributes where they say what the code means, such as `[[noreturn]]` on a function that never returns.
*   **Parameters:** Take a parameter a constructor keeps by value and move it into place; take one that is only read by `const` reference.
*   **Smart Pointers:** Use `std::unique_ptr` and `std::shared_ptr` for resource management; avoid using raw pointers.
*   **C++20/23 Features:**
    *   Leverage concepts (`concept`) to clarify template type constraints.
    *   Actively use range-based `for` loops (`for (const auto& ...)`).
    *   Use `std::ranges` to write algorithms concisely.

## 5. Documentation

*   **Comments:** Document public APIs using Doxygen-style comments.
    ```cpp
    /**
     * @brief Function that performs a specific operation.
     * @param p1 Description of the first parameter.
     * @return Description of the return value.
     */
    ```
