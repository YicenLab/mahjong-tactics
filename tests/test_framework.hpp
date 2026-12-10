#pragma once

#include <cstdint>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace mt::test {

template <typename T>
inline std::string fmt_val(const T& v) {
    std::ostringstream oss;
    if constexpr (std::is_same_v<std::decay_t<T>, uint8_t>) {
        oss << static_cast<int>(v);
    } else {
        oss << v;
    }
    return oss.str();
}

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

inline void fail(const char* expr, const char* file, int line, const std::string& extra = "") {
    std::ostringstream oss;
    oss << file << ":" << line << " assertion failed: " << expr;
    if (!extra.empty()) oss << " (" << extra << ")";
    throw std::runtime_error(oss.str());
}

} // namespace mt::test

#define MT_TEST(name)                                                         \
    static void mt_test_fn_##name();                                          \
    static ::mt::test::Registrar mt_test_reg_##name(#name, mt_test_fn_##name); \
    static void mt_test_fn_##name()

#define MT_ASSERT(cond) \
    do { if (!(cond)) ::mt::test::fail(#cond, __FILE__, __LINE__); } while (0)

#define MT_ASSERT_EQ(a, b)                                                          \
    do {                                                                            \
        auto _va = (a);                                                             \
        auto _vb = (b);                                                             \
        if (!(_va == _vb)) {                                                        \
            ::mt::test::fail(#a " == " #b, __FILE__, __LINE__,                      \
                             "got " + ::mt::test::fmt_val(_va) +                    \
                             ", expected " + ::mt::test::fmt_val(_vb));             \
        }                                                                           \
    } while (0)
