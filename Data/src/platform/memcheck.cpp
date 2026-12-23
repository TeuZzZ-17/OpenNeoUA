// Memory checks for test builds only: CMake adds this file with -DONUA_MEMORY_CHECKS=ON (Windows, Clang).
//
// - Every C++ allocation ends right before an inaccessible page and freed memory stays inaccessible for a
//   while, so reading or writing out of bounds or after delete stops the program on the faulty instruction.
// - New memory holds 0xCD, so a field nobody initialised has the same absurd value at every run.
// - The undefined-behaviour checks of -fsanitize=undefined report here and let the program continue.
//
// Reports go to stderr and to the file named by OPENNEOUA_CHECK_LOG, one line per place:
//   "UB <kind> 0x<address>"   ->   llvm-symbolizer --obj=OpenNeoUA_Engine.exe 0x<address>

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace
{

constexpr size_t PAGE = 4096;
constexpr size_t ALIGN = __STDCPP_DEFAULT_NEW_ALIGNMENT__;
constexpr uint64_t MAGIC = 0x4F4E55414D454D31ull;
constexpr int FRESH = 0xCD;
constexpr uint8_t SLACK = 0xFB;
constexpr size_t QUARANTINE = 1u << 17;

struct Header
{
    uint64_t magic;
    size_t size;
    uint8_t *user;
};

std::array<std::atomic<void *>, QUARANTINE> freedBlocks;
std::atomic<size_t> freedCount;

void Report(const char *kind, uintptr_t address)
{
    char line[128];
    const int length = std::snprintf(line, sizeof(line), "%s 0x%llx\n", kind, static_cast<unsigned long long>(address));
    std::fputs(line, stderr);
    char path[MAX_PATH];
    const DWORD got = GetEnvironmentVariableA("OPENNEOUA_CHECK_LOG", path, sizeof(path));
    if (got == 0 || got >= sizeof(path))
        return;
    const HANDLE file = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(file, line, static_cast<DWORD>(length), &written, nullptr);
    CloseHandle(file);
}

// Addresses as the linker wrote them, so that a symbolizer finds them in the file on disk.
uintptr_t FileAddress(void *address)
{
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    return reinterpret_cast<uintptr_t>(address) - base + 0x140000000ull;
}

[[noreturn]] void Stop(const char *what, void *caller)
{
    Report(what, FileAddress(caller));
    __builtin_trap();
}

void *GuardedAlloc(size_t size)
{
    const size_t used = (size + ALIGN - 1) & ~(ALIGN - 1);
    const size_t body = (used + sizeof(Header) + PAGE - 1) & ~(PAGE - 1);
    auto *base = static_cast<uint8_t *>(VirtualAlloc(nullptr, body + PAGE, MEM_RESERVE, PAGE_NOACCESS));
    if (!base || !VirtualAlloc(base, body, MEM_COMMIT, PAGE_READWRITE))
        return nullptr;
    uint8_t *user = base + body - used;
    *reinterpret_cast<Header *>(base) = {MAGIC, size, user};
    std::memset(user, FRESH, size);
    std::memset(user + size, SLACK, used - size);
    return user;
}

void GuardedFree(void *pointer, void *caller)
{
    if (!pointer)
        return;
    MEMORY_BASIC_INFORMATION info{};
    VirtualQuery(pointer, &info, sizeof(info));
    if (info.State != MEM_COMMIT)
        Stop("DOUBLE_DELETE", caller);
    const auto *header = static_cast<const Header *>(info.AllocationBase);
    if (header->magic != MAGIC || header->user != pointer)
        Stop("BAD_DELETE", caller);
    const uint8_t *user = header->user;
    for (size_t i = header->size; (i & (ALIGN - 1)) != 0; i++)
    {
        if (user[i] != SLACK)
            Stop("OVERRUN", caller);
    }
    VirtualFree(info.AllocationBase, 0, MEM_DECOMMIT);
    void *oldest = freedBlocks[freedCount++ % QUARANTINE].exchange(info.AllocationBase);
    if (oldest)
        VirtualFree(oldest, 0, MEM_RELEASE);
}

void UndefinedBehaviour(const char *kind, void *caller)
{
    static std::array<std::atomic<void *>, 4096> seen;
    for (std::atomic<void *> &slot : seen)
    {
        void *empty = nullptr;
        if (slot.compare_exchange_strong(empty, caller))
        {
            Report(kind, FileAddress(caller));
            return;
        }
        if (empty == caller)
            return;
    }
}

} // namespace

void *operator new(size_t size)
{
    if (void *pointer = GuardedAlloc(size))
        return pointer;
    throw std::bad_alloc();
}
void *operator new[](size_t size) { return operator new(size); }
void *operator new(size_t size, const std::nothrow_t &) noexcept { return GuardedAlloc(size); }
void *operator new[](size_t size, const std::nothrow_t &) noexcept { return GuardedAlloc(size); }
void operator delete(void *pointer) noexcept { GuardedFree(pointer, __builtin_return_address(0)); }
void operator delete[](void *pointer) noexcept { GuardedFree(pointer, __builtin_return_address(0)); }
void operator delete(void *pointer, size_t) noexcept { GuardedFree(pointer, __builtin_return_address(0)); }
void operator delete[](void *pointer, size_t) noexcept { GuardedFree(pointer, __builtin_return_address(0)); }
void operator delete(void *pointer, const std::nothrow_t &) noexcept { GuardedFree(pointer, __builtin_return_address(0)); }
void operator delete[](void *pointer, const std::nothrow_t &) noexcept { GuardedFree(pointer, __builtin_return_address(0)); }

// Names fixed by the compiler (-fsanitize-minimal-runtime): one report, then the program goes on.
#define ONUA_UB_HANDLER(name) \
    extern "C" void __ubsan_handle_##name##_minimal() { UndefinedBehaviour("UB " #name, __builtin_return_address(0)); }

ONUA_UB_HANDLER(type_mismatch)
ONUA_UB_HANDLER(alignment_assumption)
ONUA_UB_HANDLER(add_overflow)
ONUA_UB_HANDLER(sub_overflow)
ONUA_UB_HANDLER(mul_overflow)
ONUA_UB_HANDLER(negate_overflow)
ONUA_UB_HANDLER(divrem_overflow)
ONUA_UB_HANDLER(shift_out_of_bounds)
ONUA_UB_HANDLER(out_of_bounds)
ONUA_UB_HANDLER(local_out_of_bounds)
ONUA_UB_HANDLER(vla_bound_not_positive)
ONUA_UB_HANDLER(float_cast_overflow)
ONUA_UB_HANDLER(load_invalid_value)
ONUA_UB_HANDLER(invalid_builtin)
ONUA_UB_HANDLER(nonnull_arg)
ONUA_UB_HANDLER(nonnull_return)
ONUA_UB_HANDLER(pointer_overflow)

// Nothing sensible can follow these two.
#define ONUA_UB_STOP(name) \
    extern "C" [[noreturn]] void __ubsan_handle_##name() { Stop("UB " #name, __builtin_return_address(0)); }

ONUA_UB_STOP(builtin_unreachable_minimal)
ONUA_UB_STOP(builtin_unreachable_minimal_abort)
ONUA_UB_STOP(missing_return_minimal)
ONUA_UB_STOP(missing_return_minimal_abort)
