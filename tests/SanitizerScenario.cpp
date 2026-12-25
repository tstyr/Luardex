#include <memory>

// Reads memory that it has given back. Built only with AddressSanitizer, whose report is what the test expects:
// without it, a run in which every test passes would not show that anything was being checked.
int main() {
    auto value=std::make_unique<int[]>(4);
    const volatile int* gone=value.get();
    value.reset();
    return gone[1]&1;
}
