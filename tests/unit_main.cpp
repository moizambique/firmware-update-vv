#include <cstdio>

#include "check.hpp"

int main() {
    int run = 0;
    for (const auto& c : testing::registry()) {
        const int before = testing::failures();
        c.fn();
        ++run;
        std::printf("%s %s\n", testing::failures() == before ? "[ ok ]" : "[FAIL]", c.name);
    }
    std::printf("%d tests, %d failed checks\n", run, testing::failures());
    return testing::failures() == 0 ? 0 : 1;
}
