#include "test_framework.hpp"

#include <exception>
#include <iostream>

int main() {
    int passed = 0;
    int failed = 0;
    for (const auto& tc : mt::test::registry()) {
        try {
            tc.fn();
            std::cout << "[PASS] " << tc.name << "\n";
            ++passed;
        } catch (const std::exception& ex) {
            std::cerr << "[FAIL] " << tc.name << " -> " << ex.what() << "\n";
            ++failed;
        }
    }
    std::cout << "\nSummary: " << passed << " passed, " << failed << " failed.\n";
    return failed == 0 ? 0 : 1;
}
