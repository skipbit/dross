#pragma once

// Counts what operator new and operator delete do in the allocation test,
// and can make one allocation fail. The replacements live in a translation
// unit of their own, so the compiler does not inline them into a test.
namespace dross_test {

// The allocations and deallocations made so far in the program.
long allocations() noexcept;
long deallocations() noexcept;

// Lets count more allocations succeed, then throws std::bad_alloc from the
// next one and lets every one after it succeed again; -1 lets every
// allocation succeed.
void fail_allocation_after(long count) noexcept;

}  // namespace dross_test
