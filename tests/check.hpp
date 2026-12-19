#pragma once
// Tiny test harness: TEST(name) { CHECK(cond); } registers and runs from tests/unit_main.cpp.
#include <cstdio>
#include <vector>

namespace testing {

struct Case {
    const char* name;
    void (*fn)();
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int n = 0;
    return n;
}

struct Register {
    Register(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

}  // namespace testing

#define TEST(name)                                          \
    static void name();                                     \
    static testing::Register register_##name(#name, name);  \
    static void name()

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            ++testing::failures();                                               \
        }                                                                        \
    } while (0)
