// Tiny test harness for the orion_core_import_tests binary: no framework, no globals beyond a registry.
#pragma once

#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace orion_test {

struct Case {
    std::string name;
    std::function<void()> fn;
};

std::vector<Case>& registry();
void fail(const std::string& message, const char* file, int line);
int failure_count();

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

template <class T>
std::string
show(const T& value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

} // namespace orion_test

#define TEST(name) \
    static void test_##name(); \
    static orion_test::Registrar registrar_##name(#name, test_##name); \
    static void test_##name()

#define CHECK(cond) \
    do { if (!(cond)) orion_test::fail("CHECK failed: " #cond, __FILE__, __LINE__); } while (0)

#define CHECK_EQ(actual, expected) \
    do { \
        const auto& a_ = (actual); const auto& e_ = (expected); \
        if (!(a_ == e_)) orion_test::fail( \
            std::string("CHECK_EQ failed: " #actual " == " #expected "\n    actual:   ") + orion_test::show(a_) \
                + "\n    expected: " + orion_test::show(e_), __FILE__, __LINE__); \
    } while (0)

#define CHECK_OK(err_expr) \
    do { \
        const orion::Error e_ = (err_expr); \
        if (e_) orion_test::fail(std::string("expected success, got: ") + e_.message(), __FILE__, __LINE__); \
    } while (0)

#define CHECK_ERR(err_expr) \
    do { \
        const orion::Error e_ = (err_expr); \
        if (!e_) orion_test::fail("expected an error, got success: " #err_expr, __FILE__, __LINE__); \
    } while (0)
