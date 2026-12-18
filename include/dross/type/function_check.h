#pragma once

#include <functional>
#include <type_traits>

namespace dross {

/**
 * @brief Stops the program when a function given to the library is empty.
 *
 * Only the library's own functions that take a function use it. An empty
 * function is what std::function takes as empty: a null function pointer, a
 * null member pointer, or an empty std::function of any signature. A function
 * of any other type is never empty, whatever its operator bool says.
 */
class function_check final {
public:
    function_check() = delete;

    /**
     * @brief Stop the program when function is empty.
     * @param function The function to look at
     * @param where The function of the library it was given to
     * @param rule What to write when it is empty, such as "the task is empty"
     *
     * Writes where and rule to standard error and calls std::terminate().
     */
    template <typename F>
    static void require(const F& function, const char* where, const char* rule) noexcept
    {
        if (is_empty<std::decay_t<F>>(function)) {
            stop(where, rule);
        }
    }

private:
    // A class derived from a std::function is not one, since std::function
    // never takes such a class as empty either.
    template <typename F>
    struct is_std_function : std::false_type { };

    template <typename R, typename... Args>
    struct is_std_function<std::function<R(Args...)>> : std::true_type { };

    template <typename F>
    static bool is_empty(const F& function) noexcept
    {
        if constexpr (std::is_function_v<std::remove_pointer_t<F>> || std::is_member_pointer_v<F> || is_std_function<F>::value) {
            return (function == nullptr);
        } else {
            return false;
        }
    }

    [[noreturn]] static void stop(const char* where, const char* rule) noexcept;
};

}  // namespace dross
