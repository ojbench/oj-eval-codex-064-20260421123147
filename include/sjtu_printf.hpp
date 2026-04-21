#pragma once
#include <array>
#include <concepts>
#include <cstddef>
#include <exception>
#include <iostream>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace sjtu {

using sv_t = std::string_view;

struct format_error : std::exception {
public:
    explicit format_error(const char *msg = "invalid format") : msg_(msg) {}
    auto what() const noexcept -> const char * override { return msg_; }

private:
    const char *msg_;
};

// string-like concept

template <typename T>
concept string_like = std::same_as<std::decay_t<T>, std::string> ||
                      std::same_as<std::decay_t<T>, std::string_view> ||
                      std::same_as<std::decay_t<T>, const char *> ||
                      std::same_as<std::decay_t<T>, char *>;

// Compile-time checked format string

template <typename... Args>
struct format_string {
public:
    consteval explicit format_string(const char *fmt) : fmt_str(fmt) {
        parse_and_validate();
    }

    constexpr auto get_format() const -> std::string_view { return fmt_str; }
    constexpr auto get_codes() const -> std::span<const char> { return spec_codes; }

private:
    inline static constexpr std::size_t Nm = sizeof...(Args);
    std::string_view fmt_str{};
    std::array<char, Nm> spec_codes{};

    consteval static bool is_specifier_char(char c) {
        return c == 's' || c == 'd' || c == 'u' || c == '_';
    }

    consteval void parse_and_validate() {
        std::size_t count = 0;
        for (std::size_t i = 0; i < fmt_str.size(); ++i) {
            if (fmt_str[i] != '%') continue;
            if (i + 1 >= fmt_str.size()) {
                throw format_error{"missing specifier after '%'}";
            }
            char c = fmt_str[i + 1];
            if (c == '%') { // escaped percent
                ++i; // skip next
                continue;
            }
            if (!is_specifier_char(c)) {
                throw format_error{"invalid specifier"};
            }
            if (count >= Nm) {
                throw format_error{"too many specifiers"};
            }
            spec_codes[count++] = c;
            ++i; // skip specifier char
        }
        if (count != Nm) {
            throw format_error{count < Nm ? "too few specifiers" : "too many specifiers"};
        }
        // Check each argument matches its specifier
        validate_arg_types_helper<0, Args...>();
    }

    template <typename T>
    consteval static bool ok_for(char code) {
        if (code == '_') return true;
        if (code == 's') return string_like<T>;
        if (code == 'd') return std::integral<std::remove_reference_t<T>>;
        if (code == 'u') return std::integral<std::remove_reference_t<T>>;
        return false;
    }

    template <typename T, std::size_t I>
    consteval void check_at() {
        if (!ok_for<T>(spec_codes[I])) {
            throw format_error{"specifier/type mismatch"};
        }
    }

    template <std::size_t I, typename T, typename... Rest>
    consteval void validate_arg_types_helper() {
        check_at<T, I>();
        if constexpr (sizeof...(Rest) > 0) validate_arg_types_helper<I + 1, Rest...>();
    }

    template <std::size_t I>
    consteval void validate_arg_types_helper() {}
};

template <typename... Args>
using format_string_t = format_string<std::decay_t<Args>...>;

// Runtime formatting

template <typename T>
inline void format_value(std::ostream &os, const T &val, char code);

inline void format_value(std::ostream &os, const std::string &val, char code) {
    if (code == 's' || code == '_') {
        os << std::string_view(val);
    } else {
        throw format_error{"invalid specifier for string"};
    }
}
inline void format_value(std::ostream &os, const std::string_view &val, char code) {
    if (code == 's' || code == '_') {
        os << val;
    } else {
        throw format_error{"invalid specifier for string"};
    }
}
inline void format_value(std::ostream &os, const char *val, char code) {
    if (code == 's' || code == '_') {
        os << std::string_view(val ? val : "");
    } else {
        throw format_error{"invalid specifier for string"};
    }
}
inline void format_value(std::ostream &os, char *val, char code) {
    format_value(os, static_cast<const char *>(val), code);
}

template <typename T>
    requires(std::integral<T> && std::is_signed_v<T>)
inline void format_value(std::ostream &os, const T &val, char code) {
    if (code == 'd' || code == '_') {
        os << static_cast<long long>(val);
    } else if (code == 'u') {
        os << static_cast<unsigned long long>(static_cast<std::make_unsigned_t<T>>(val));
    } else {
        throw format_error{"invalid specifier for signed integer"};
    }
}

template <typename T>
    requires(std::integral<T> && std::is_unsigned_v<T>)
inline void format_value(std::ostream &os, const T &val, char code) {
    if (code == 'u' || code == '_') {
        os << static_cast<unsigned long long>(val);
    } else if (code == 'd') {
        os << static_cast<long long>(val);
    } else {
        throw format_error{"invalid specifier for unsigned integer"};
    }
}

template <typename T>
inline void format_value(std::ostream &os, const std::vector<T> &vec, char code) {
    if (code != '_') {
        throw format_error{"invalid specifier for vector"};
    }
    os << '[';
    for (std::size_t i = 0; i < vec.size(); ++i) {
        if (i) os << ',';
        format_value(os, vec[i], '_');
    }
    os << ']';
}

template <typename T>
inline void format_value(std::ostream &os, const T &val, char code) {
    if (code != '_') {
        throw format_error{"invalid specifier for value"};
    }
    os << val;
}

template <std::size_t I = 0, typename... Ts>
inline void format_nth(std::ostream &os, const std::tuple<const Ts&...> &tp, std::size_t idx, char spec) {
    if constexpr (I < sizeof...(Ts)) {
        if (idx == I) {
            format_value(os, std::get<I>(tp), spec);
        } else {
            format_nth<I + 1>(os, tp, idx, spec);
        }
    } else {
        throw format_error{"argument index out of range"};
    }
}

template <typename... Args>
inline auto printf(format_string_t<Args...> fmt, const Args &...args) -> void {
    auto sv = fmt.get_format();
    auto tp = std::tuple<const Args&...>(args...);
    std::size_t arg_idx = 0;

    std::size_t cursor = 0;
    while (true) {
        auto pos = sv.find('%', cursor);
        if (pos == sv_t::npos) {
            auto tail = sv.substr(cursor);
            if (!tail.empty()) {
                std::cout.write(tail.data(), static_cast<std::streamsize>(tail.size()));
            }
            break;
        }
        if (pos > cursor) {
            auto raw = sv.substr(cursor, pos - cursor);
            std::cout.write(raw.data(), static_cast<std::streamsize>(raw.size()));
        }
        if (pos + 1 >= sv.size()) {
            throw format_error{"missing specifier after '%'}";
        }
        char spec = sv[pos + 1];
        if (spec == '%') {
            std::cout.put('%');
            cursor = pos + 2;
            continue;
        }
        format_nth(std::cout, tp, arg_idx, spec);
        ++arg_idx;
        cursor = pos + 2;
    }
}

} // namespace sjtu
