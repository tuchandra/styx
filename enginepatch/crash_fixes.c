// Small fixes for engine crashes and limits: UpdateSortScore's stack frame, the thread frame allocator, and
// Obstacle::IsObscuring's null-animation guard (see main.c).

#include "common.h"

void install_sort_score_fix(void) {
    // sub/add sp, sp, #imm12: imm12 is bits 21:10. 816 -> 4080 (the largest 16-aligned imm12).
    // Check both before changing either: a patched prologue with an unpatched epilogue would corrupt the stack.
    if (*(const uint32_t *)G(kSortScoreSubSp) != 0xd10cc3ff || *(const uint32_t *)G(kSortScoreAddSp) != 0x910cc3ff) {
        logf_("Obstacle::UpdateSortScore: unexpected instructions; not patching");
        return;
    }
    int ok = patch_instruction((uintptr_t)G(kSortScoreSubSp), 0xd10cc3ff, 0xd13fc3ff) &&
             patch_instruction((uintptr_t)G(kSortScoreAddSp), 0x910cc3ff, 0x913fc3ff);
    logf_("Obstacle::UpdateSortScore frame 816 -> 4080 bytes (attached-obstacle list 64 -> 880): %s",
          ok ? "patched" : "FAILED");
}

// Each thread's frame allocator (sgg::ThreadBumpAllocator, made on first use) is 200 KB; the constructor ignores its
// size argument and loads the constant twice: for posix_memalign and for the capacity it checks against. Hell2Modding
// raises it to 20 MB because mods overflow it (the engine then logs "ThreadBumpAllocator out of memory" and the caller
// gets null). Each mov/movk pair becomes mov #0 / movk #0x140, lsl #16 (0x1400000). The memory is only reserved:
// untouched pages cost nothing.

void install_frame_allocator_size(void) {
    const uint32_t *cap = (const uint32_t *)G(kBumpCtorCapacity), *alloc = (const uint32_t *)G(kBumpCtorAlloc);
    if (cap[0] != 0x52840014 || cap[1] != 0x72a00074 || alloc[0] != 0x52840002 || alloc[1] != 0x72a00062) {
        logf_("ThreadBumpAllocator: unexpected instructions; not patching");
        return;
    }
    // Size first, then capacity: a capacity larger than the block would overrun it.
    int ok = patch_instruction((uintptr_t)&alloc[0], 0x52840002, 0x52800002) &&
             patch_instruction((uintptr_t)&alloc[1], 0x72a00062, 0x72a02802) &&
             patch_instruction((uintptr_t)&cap[0], 0x52840014, 0x52800014) &&
             patch_instruction((uintptr_t)&cap[1], 0x72a00074, 0x72a02814);
    logf_("ThreadBumpAllocator 200 KB -> 20 MB: %s", ok ? "patched" : "FAILED");
}

// ---- Obstacle::IsObscuring guard ----

// The original starts: mov w8, #0; cbz x1, <return w8>; cmp x1, x0; b.eq <return w8>; then its prologue. The branches
// are PC-relative, so instead of a trampoline we do those two checks here and enter the original at its prologue
// (+16), which runs the rest of the function and returns to us.
typedef bool (*IsObscuringFn)(void *self, void *thing);
static const uint32_t kIsObscuringStart[4] = {0x52800008, 0xb40003a1, 0xeb00003f, 0x54000360};

static bool my_is_obscuring(void *self, void *thing) {
    if (!thing || thing == self) return false;
    if (*(void **)((char *)self + 0x110) == NULL) return false;  // pAnim
    return ((IsObscuringFn)((uintptr_t)G(kIsObscuring) + 16))(self, thing);
}

void install_is_obscuring_guard(void) {
    int ok = memcmp((const void *)G(kIsObscuring), kIsObscuringStart, sizeof kIsObscuringStart) == 0 &&
             redirect((uintptr_t)G(kIsObscuring), (void *)my_is_obscuring);
    logf_("Obstacle::IsObscuring: null-animation guard %s", ok ? "installed" : "NOT installed (unexpected code)");
}
