// Logging, the slide, and the helpers that patch the game's code in memory.

#include "common.h"

uintptr_t gSlide;

FILE *gLog;
struct timespec gStart;

void logf_(const char *fmt, ...) {
    if (!gLog) return;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double t = (now.tv_sec - gStart.tv_sec) + (now.tv_nsec - gStart.tv_nsec) / 1e9;
    fprintf(gLog, "%8.3f ", t);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(gLog, fmt, ap);
    va_end(ap);
    fputc('\n', gLog);
    fflush(gLog);
}

// ---- code patching ----

// Overwrite `at` with `ldr x16, #8; br x16; .quad target`. The originals are never called again.
int redirect(uintptr_t at, void *target) {
    uint32_t code[4] = {0x58000050, 0xd61f0200, (uint32_t)(uintptr_t)target, (uint32_t)((uintptr_t)target >> 32)};
    vm_address_t page = at & ~(vm_address_t)(vm_page_size - 1);
    vm_size_t size = ((at + sizeof code + vm_page_size - 1) & ~(vm_address_t)(vm_page_size - 1)) - page;
    kern_return_t kr = vm_protect(mach_task_self(), page, size, FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
    if (kr != KERN_SUCCESS) {
        logf_("vm_protect RW at %#lx failed: %d (%s)", (unsigned long)at, kr, mach_error_string(kr));
        return 0;
    }
    memcpy((void *)at, code, sizeof code);
    kr = vm_protect(mach_task_self(), page, size, FALSE, VM_PROT_READ | VM_PROT_EXECUTE);
    if (kr != KERN_SUCCESS) {
        logf_("vm_protect RX at %#lx failed: %d (%s)", (unsigned long)at, kr, mach_error_string(kr));
        return 0;
    }
    sys_icache_invalidate((void *)at, sizeof code);
    return 1;
}

// Replace one instruction, after checking it's the expected one.
int patch_instruction(uintptr_t at, uint32_t expected, uint32_t replacement) {
    if (*(const uint32_t *)at != expected) {
        logf_("patch at %#lx: found %#x, expected %#x; not patching", (unsigned long)at, *(const uint32_t *)at, expected);
        return 0;
    }
    vm_address_t page = at & ~(vm_address_t)(vm_page_size - 1);
    if (vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) !=
        KERN_SUCCESS)
        return 0;
    *(uint32_t *)at = replacement;
    if (vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ | VM_PROT_EXECUTE) != KERN_SUCCESS)
        return 0;
    sys_icache_invalidate((void *)at, 4);
    return 1;
}

// Replace one pointer in read-only data (__DATA_CONST), after checking it holds the expected one.
int patch_pointer(uintptr_t at, const void *expected, const void *replacement) {
    if (*(const void *const *)at != expected) {
        logf_("patch at %#lx: found %p, expected %p; not patching", (unsigned long)at, *(const void *const *)at,
              expected);
        return 0;
    }
    vm_address_t page = at & ~(vm_address_t)(vm_page_size - 1);
    if (vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) !=
        KERN_SUCCESS)
        return 0;
    *(const void **)at = replacement;
    return vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ) == KERN_SUCCESS;
}

// Copy the first 4 instructions of fn (they must be position-independent) and jump back to fn + 16.
void *make_trampoline(uintptr_t fn) {
    uint32_t *t = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (t == MAP_FAILED) return NULL;
    memcpy(t, (const void *)fn, 16);
    t[4] = 0x58000050;  // ldr x16, #8
    t[5] = 0xd61f0200;  // br x16
    uint64_t back = fn + 16;
    memcpy(&t[6], &back, 8);
    if (mprotect(t, 16384, PROT_READ | PROT_EXEC) != 0) {
        logf_("mprotect RX of trampoline failed");
        return NULL;
    }
    sys_icache_invalidate(t, 32);
    return t;
}
