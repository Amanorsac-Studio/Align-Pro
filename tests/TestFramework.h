// Minimal dependency-free test framework shared by all alignpro tests.
// Usage:
//   TEST_CASE(name) { CHECK(x == y); CHECK_NEAR(a, b, tol); REQUIRE(cond); }
//   int main() { return alignpro::test::runAll(); }
#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace alignpro::test {

struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
inline int& failures() { static int f = 0; return f; }
struct RequireFailed {};

struct Registrar {
    Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};

inline void reportFail(const char* file, int line, const std::string& msg) {
    ++failures();
    std::printf("    FAIL %s:%d: %s\n", file, line, msg.c_str());
}

inline int runAll() {
    int failedCases = 0;
    for (auto& c : registry()) {
        int before = failures();
        std::printf("[ RUN  ] %s\n", c.name);
        try { c.fn(); }
        catch (RequireFailed&) {}
        catch (std::exception& e) { reportFail("<exception>", 0, e.what()); }
        if (failures() != before) { ++failedCases; std::printf("[ FAIL ] %s\n", c.name); }
        else                      std::printf("[  OK  ] %s\n", c.name);
    }
    std::printf("\n%zu cases, %d failed\n", registry().size(), failedCases);
    return failedCases == 0 ? 0 : 1;
}

} // namespace alignpro::test

#define AP_CONCAT2(a, b) a##b
#define AP_CONCAT(a, b) AP_CONCAT2(a, b)
#define TEST_CASE(name)                                                                     \
    static void AP_CONCAT(apTest_, __LINE__)();                                             \
    static alignpro::test::Registrar AP_CONCAT(apReg_, __LINE__)(name, AP_CONCAT(apTest_, __LINE__)); \
    static void AP_CONCAT(apTest_, __LINE__)()

#define CHECK(cond)                                                                          \
    do { if (!(cond)) alignpro::test::reportFail(__FILE__, __LINE__, "CHECK(" #cond ")"); } while (0)
#define REQUIRE(cond)                                                                        \
    do { if (!(cond)) { alignpro::test::reportFail(__FILE__, __LINE__, "REQUIRE(" #cond ")"); \
         throw alignpro::test::RequireFailed{}; } } while (0)
#define CHECK_NEAR(a, b, tol)                                                                \
    do { const double _a = (double)(a), _b = (double)(b), _t = (double)(tol);                \
         if (!(std::fabs(_a - _b) <= _t))                                                    \
             alignpro::test::reportFail(__FILE__, __LINE__, std::string("CHECK_NEAR(" #a ", " #b ") got ") \
                 + std::to_string(_a) + " vs " + std::to_string(_b) + " (tol " + std::to_string(_t) + ")"); } while (0)
