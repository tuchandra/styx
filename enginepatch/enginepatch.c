// enginepatch (was "the probe", docs/history.md stage 8): watch and optionally enlarge the engine's string-intern table, from a dylib loaded with
// DYLD_INSERT_LIBRARIES. The game's entitlements allow that (allow-dyld-environment-variables,
// disable-library-validation, allow-unsigned-executable-memory), so the install itself is untouched.
//
// Env:
//   ENGINEPATCH_LOG          log file path (required; nothing happens without it)
//   ENGINEPATCH_INTERN_MODE  "observe" (default): log the table's fill level.
//                    "replace": also redirect sgg::HashGuid::StringIntern and ::Lookup to tables 8x larger
//                    (2,097,152 slots, 64 MB of strings), like Hell2Modding's hook_sgg_HashGuid_StringIntern.
//   ENGINEPATCH_AUDIO=1      also log every sgg::AudioManager::LoadVoiceBank / LoadBank call (through trampolines that call
//                    the originals) and dump the voice-bank actor list (AudioData::Data mActors) once it's filled.
//   ENGINEPATCH_SKIP_BANKS / ENGINEPATCH_SKIP_VOICE   comma-separated names (a trailing * matches a prefix): with ENGINEPATCH_AUDIO=1, those
//                    LoadBank / LoadVoiceBank calls are logged and skipped, to bisect which load breaks FMOD.
//   ENGINEPATCH_NO_BINK=1, ENGINEPATCH_NO_SPRITE_OUTLINE=1, ENGINEPATCH_NO_TETHERS=1, ENGINEPATCH_NO_TEXT_BUFFERS=1
//                           leave out those fixes (below).
//   ENGINEPATCH_BINK_TEST=flash:RRGGBBAA or outline:RRGGBBAA   draw every plain Bink draw as a flash or an outline,
//                    to check the fix on the main menu (its background is a Bink movie).
//
// Always on: flashes and outlines on Bink-animated drawables, and 2D outlines from AddOutline (sections below).
// Always on: each thread's frame allocator is 20 MB instead of 200 KB, as in Hell2Modding.
//
// Always on: FMOD::Studio::System::getEvent is interposed (dyld __interpose) so "event:{guid}" becomes "{guid}". The
// engine prefixes every sound name with "event:", and FMOD only parses a bare "{guid}" as an ID, so the mod's music
// (its tracks are named by GUID) silently failed to play. Hell2Modding's hook_fmodstudio_getevent does the same.
// Failed lookups are logged; with ENGINEPATCH_AUDIO=1, every GUID lookup is.
//
// Always on: sgg::Obstacle::UpdateSortScore gets a bigger stack frame. It walks an obstacle's tree of attached
// obstacles with a 64-entry pending list on the stack and no bounds check; Hades 1's Asphodel rooms (X_Intro first)
// attach more than that to the island, so the list overran the stack canary and the game aborted
// (__stack_chk_fail) on the room's first frame. The list sits just below the canary, and the canary is addressed from
// the frame pointer, so raising the frame size (the prologue's sub sp and the epilogue's add sp) from 816 to 4080
// bytes gives the list 880 entries. Nothing else in the function depends on the frame size.
//
// Always on: sgg::Obstacle::IsObscuring returns false for an obstacle with no animation (pAnim, offset 0x110, null),
// as Hell2Modding's hook_sgg_Obstacle_IsObscuring does. One of its paths reads this->pAnim unchecked, and some of the
// mod's obstacles have none: the game crashed (SIGSEGV reading 0x98) after the Asterius miniboss in Elysium.
//
// Always on: sgg::GameAssetManager::LoadPackage is hooked to apply the mod's rom.data.load_package_overrides_set
// lists, as Hell2Modding's hook_LoadPackage does: loading a listed package loads the whole list in its place. The lists
// come from Content/Scripts/Modloader/package_overrides.tsv (written by the offline build). This is how each region's map
// group package brings in Hades 1's effects (ModsNikkelMHadesBiomesFxOriginal) and the other shared packages.
//
// Addresses are link-time addresses from `nm` for one build (UUID below); the dylib refuses any other build.
// The engine reads interned strings only through sgg::HashGuid::gStringBuffer, and only StringIntern, Lookup and
// the App constructor's inlined init touch the tables (docs/history.md, stage 8), so replacing the two functions and
// pointing gStringBuffer at our buffer is the whole change.

#include <fcntl.h>
#include <libkern/OSCacheControl.h>
#include <math.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static const uint8_t kExpectedUUID[16] = {0x35, 0xCD, 0x2E, 0x50, 0x2D, 0x78, 0x3A, 0x63,
                                          0x83, 0x5B, 0x3E, 0xB1, 0x22, 0x4C, 0x6D, 0x65};

enum : uintptr_t {
    kStringIntern = 0x1002afbb8,
    kLookup = 0x1002b0b5c,
    kHash = 0x1002affb0,
    kSeedString = 0x1004417f8,  // what the original init interns first, so it gets offset 0
    kInitialized = 0x10511f298,
    kBufferLen = 0x10601f2a0,
    kItemCount = 0x10601f2a4,
    kGStringBuffer = 0x1064b8630,
    kStringsBufferLen = 0x103d0bd50,
    kTempStringsBufferLen = 0x103d0bd60,
    kLoadVoiceBank = 0x1001096d8,  // sgg::AudioManager::LoadVoiceBank(char const*, PackageGroup)
    kLoadBank = 0x1001087f4,       // sgg::AudioManager::LoadBank(eastl::string_view, PackageGroup)
    kLoadPackage = 0x1001629f4,    // sgg::GameAssetManager::LoadPackage(sgg::HashGuid, sgg::PackageGroup)
    kIsObscuring = 0x10023d270,    // sgg::Obstacle::IsObscuring(sgg::Thing*)
    kActors = 0x10444c3a0,         // AudioData::Data + 0x90: eastl::vector<ActorData> (48 bytes, name first)
    kAudioMemoryPoolSize = 0x10601fc80,       // MB; 0 = FMOD without a fixed pool (what Hell2Modding sets)
    kAudioMemoryPoolVoiceSize = 0x10601fc84,  // MB, added to the above
    kLuaMemoryPoolSize = 0x1062ab670,
    kSortScoreSubSp = 0x1002399d4,  // sgg::Obstacle::UpdateSortScore: sub sp, sp, #816
    kSortScoreAddSp = 0x100239a18,  //   and its only epilogue: add sp, sp, #816  // MB; default 150; 0 = no fixed pool (what Hell2Modding sets)
};
static const uint32_t kOrigSlots = 262144, kOrigBufferBytes = 12582912;
static const uint32_t kStringsBufferBytes = 7340032, kTempStringsBufferBytes = 262144;

static const uint32_t kSlots = kOrigSlots * 8;
static const uint32_t kBufferBytes = 64u << 20;

static uintptr_t gSlide;
#define G(addr) ((void *)((uintptr_t)(addr) + gSlide))

static FILE *gLog;
static struct timespec gStart;

static void logf_(const char *fmt, ...) {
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

// ---- replacement tables ----

typedef uint64_t (*HashFn)(const char *, unsigned long);
static HashFn gHash;
static uint64_t *gHashes;
static uint32_t *gIndices;
static char *gBuffer;
static uint32_t gBufferLen, gItemCount;
static pthread_rwlock_t gLock = PTHREAD_RWLOCK_INITIALIZER;
static int gReplaced;

static int find_slot(uint64_t hash, uint32_t *slot) {
    uint32_t i = (uint32_t)hash & (kSlots - 1);
    while (gIndices[i] != UINT32_MAX) {
        if (gHashes[i] == hash) {
            *slot = i;
            return 1;
        }
        i = (i + 1) & (kSlots - 1);
    }
    *slot = i;
    return 0;
}

static uint32_t my_string_intern(const char *s, unsigned long length) {
    if (!s) return 0;
    if (!length) length = strlen(s);
    uint32_t len = (uint32_t)length;
    uint64_t hash = gHash(s, len);
    uint32_t slot;

    pthread_rwlock_rdlock(&gLock);
    int found = find_slot(hash, &slot);
    uint32_t id = found ? gIndices[slot] : 0;
    pthread_rwlock_unlock(&gLock);
    if (found) return id;

    pthread_rwlock_wrlock(&gLock);
    if (find_slot(hash, &slot)) {
        id = gIndices[slot];
    } else if ((uint64_t)gBufferLen + len + 1 > kBufferBytes || gItemCount + 1 >= kSlots) {
        logf_("OVERFLOW: buffer %u + %u bytes, %u items; returning 0", gBufferLen, len, gItemCount);
        id = 0;
    } else {
        id = gBufferLen;
        memcpy(gBuffer + id, s, len);
        gBuffer[id + len] = 0;
        gBufferLen += len + 1;
        gItemCount++;
        gHashes[slot] = hash;
        gIndices[slot] = id;
        // Mirror into the engine's counters so the observer (and anything else) sees the real fill level.
        *(uint32_t *)G(kBufferLen) = gBufferLen;
        *(uint32_t *)G(kItemCount) = gItemCount;
    }
    pthread_rwlock_unlock(&gLock);
    return id;
}

static uint32_t my_lookup(const char *s, unsigned long length) {
    if (!s) return 0;
    if (!length) length = strlen(s);
    uint64_t hash = gHash(s, (uint32_t)length);
    uint32_t slot;
    pthread_rwlock_rdlock(&gLock);
    uint32_t id = find_slot(hash, &slot) ? gIndices[slot] : 0;
    pthread_rwlock_unlock(&gLock);
    return id;
}

// ---- code patching ----

// Overwrite `at` with `ldr x16, #8; br x16; .quad target`. The originals are never called again.
static int redirect(uintptr_t at, void *target) {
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
static int patch_instruction(uintptr_t at, uint32_t expected, uint32_t replacement) {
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
static int patch_pointer(uintptr_t at, const void *expected, const void *replacement) {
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

static void install_sort_score_fix(void) {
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
enum : uintptr_t {
    kBumpCtorCapacity = 0x1002723b8,  // mov w20, #0x2000; movk w20, #0x3, lsl #16  (stored at +0x18)
    kBumpCtorAlloc = 0x1002723e4,     // mov w2, #0x2000; movk w2, #0x3, lsl #16    (posix_memalign size)
};

static void install_frame_allocator_size(void) {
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

// ---- audio diagnostics ----

// Copy the first 4 instructions of fn (they must be position-independent) and jump back to fn + 16.
static void *make_trampoline(uintptr_t fn) {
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

// eastl::string (24 bytes): byte 23 >= 0 means inline (size = 23 - byte 23), else {char *data, size_t size, ...}.
static void eastl_string(const uint8_t *s, const char **data, size_t *size) {
    int8_t last = (int8_t)s[23];
    if (last >= 0) {
        *data = (const char *)s;
        *size = 23 - last;
    } else {
        *data = *(const char *const *)s;
        *size = *(const size_t *)(s + 8);
    }
}

static int actor_count(void) {
    const uint8_t *const *v = (const uint8_t *const *)G(kActors);
    return v[0] ? (int)((v[1] - v[0]) / 48) : 0;
}

static int is_actor(const char *name) {
    const uint8_t *const *v = (const uint8_t *const *)G(kActors);
    size_t len = strlen(name);
    for (const uint8_t *e = v[0]; e && e < v[1]; e += 48) {
        const char *d;
        size_t n;
        eastl_string(e, &d, &n);
        if (n == len && memcmp(d, name, n) == 0) return 1;
    }
    return 0;
}

static void dump_actors(void) {
    const uint8_t *const *v = (const uint8_t *const *)G(kActors);
    char line[16384];
    size_t at = 0;
    for (const uint8_t *e = v[0]; e && e < v[1]; e += 48) {
        const char *d;
        size_t n;
        eastl_string(e, &d, &n);
        if (at + n + 2 < sizeof line) at += snprintf(line + at, sizeof line - at, "%.*s ", (int)n, d);
    }
    line[at] = 0;
    logf_("audio: %d actors: %s", actor_count(), line);
}

typedef void (*LoadVoiceBankFn)(const char *, uint32_t);
typedef void (*LoadBankFn)(const char *, size_t, uint32_t);
static LoadVoiceBankFn gOrigLoadVoiceBank;
static LoadBankFn gOrigLoadBank;

// Does `name` (length n) match one of the comma-separated patterns in env var `var`? "Foo*" matches a prefix.
static int env_matches(const char *var, const char *name, size_t n) {
    const char *list = getenv(var);
    while (list && *list) {
        const char *end = strchr(list, ',');
        size_t len = end ? (size_t)(end - list) : strlen(list);
        if (len && list[len - 1] == '*' ? (n >= len - 1 && memcmp(name, list, len - 1) == 0)
                                        : (n == len && memcmp(name, list, len) == 0))
            return 1;
        list = end ? end + 1 : NULL;
    }
    return 0;
}

static void my_load_voice_bank(const char *name, uint32_t group) {
    if (name && env_matches("ENGINEPATCH_SKIP_VOICE", name, strlen(name))) {
        logf_("audio: SKIPPED LoadVoiceBank(\"%s\")", name);
        return;
    }
    logf_("audio: LoadVoiceBank(\"%s\", group %u)%s", name ? name : "(null)", group & 0xff,
          name && !is_actor(name) ? "  NOT AN ACTOR: the engine will skip it" : "");
    gOrigLoadVoiceBank(name, group);
}

static void my_load_bank(const char *data, size_t size, uint32_t group) {
    if (env_matches("ENGINEPATCH_SKIP_BANKS", data, size)) {
        logf_("audio: SKIPPED LoadBank(\"%.*s\")", (int)size, data);
        return;
    }
    logf_("audio: LoadBank(\"%.*s\", group %u)", (int)size, data, group & 0xff);
    gOrigLoadBank(data, size, group);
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

static void install_is_obscuring_guard(void) {
    int ok = memcmp((const void *)G(kIsObscuring), kIsObscuringStart, sizeof kIsObscuringStart) == 0 &&
             redirect((uintptr_t)G(kIsObscuring), (void *)my_is_obscuring);
    logf_("Obstacle::IsObscuring: null-animation guard %s", ok ? "installed" : "NOT installed (unexpected code)");
}

// ---- flashes and outlines on Bink-animated drawables ----

// DrawManager::DoDraw draws any drawable with a movie (pMovie, +0x120) through its Bink case, which picks the YUVA
// effect and binds the movie's planes, whatever the drawable's own shader (mShader, +0x98) asks for. So Hades 1's
// Bink-animated enemies never showed the flasher or outline shaders: no hit or pre-attack flashes, no outlines.
// Hell2Modding's bink_rendering.cpp fixes this on Windows. Here:
// - Flashes: the Mac engine ships YRB variants of both flasher effects that take the same planes as YUVA plus
//   LerpColor, so in the Bink case we swap the effect and set LerpColor the way the non-Bink flasher case does.
// - Outlines: Windows draws the outline effect with the movie's alpha plane as the mesh texture, and makes that R8
//   plane read red as alpha (the outline shader reads alpha). Mac ships OutlineBink.frag, the outline shader reading
//   red instead, but the engine has no effect slot for it, so it's never loaded. DrawManager::Load loads one shader
//   file per effect slot, named by a table of "ShaderEffectType::<Name>" strings, and maps each name back to its slot
//   with getShaderEffectFromName. We point EditorOutline's entry at "OutlineBink" and map that name to EditorOutline's
//   slot; only the level editor uses that slot (DoDraw picks it only when ConfigOptions::EditingMode is set). Bink
//   outlines then use that slot, with the alpha plane as the mesh texture and the outline case's two uniforms.
//
// The Bink case sets the effect (byte 0 of the command-record state), then calls CmdRecord_CalculateCamera, then
// binds the planes against that effect's resources and draws. We hook CalculateCamera; when it returns into the Bink
// case, the caller's callee-saved registers are still intact at our entry: x21 the drawable, x20 its DrawableExt,
// x19 the RenderMesh, x25 the alpha plane's Texture2D (or a default texture for a movie without alpha).
enum : uintptr_t {
    kCalcCamera = 0x1000d4580,              // sgg::ForgeRenderer::CmdRecord_CalculateCamera()
    kCalcCameraPage = 0x1004e6000,          //   its first instruction: adrp x9, this page
    kDoDrawBinkCalcCameraRet = 0x1001f186c, // DoDraw's Bink case, just after its bl CmdRecord_CalculateCamera
    kSetResourceDataFloat = 0x1000d3540,    // sgg::ForgeRenderer::CmdRecord_SetResourceDataFloat(HashGuid, float)
    kSetResourceDataFloat2 = 0x1000d36c8,   //   ...Float2(HashGuid, float, float)
    kSetResourceDataFloat4 = 0x1000d3854,   //   ...Float4(HashGuid, float, float, float, float)
    kLerpColorGuid = 0x10444cb80,           // DoDraw's statics: lerpColorGuid,
    kOutlineThresholdGuid = 0x10444caf0,    //   uOutlineThreshold,
    kStepSizeGuid = 0x10444cad0,            //   uStepSize
    kRecordEffect = 0x1004e6bc0,            // command-record state; byte 0 is the EShaderEffectType
    kGetShaderEffectFromName = 0x1000cd028, // sgg::getShaderEffectFromName(HashGuid): shader file name -> effect slot
    kEffectNames = 0x10048c5f8,             // const char *[40], "ShaderEffectType::<Name>", read by DrawManager::Load
    kEditorOutlineName = 0x100449a76,       //   entry 0x10: "ShaderEffectType::EditorOutline"
};
enum { kShaderOutline = 2, kShaderFlasher = 5, kShaderFlasherAddColor = 6 };  // Drawable mShader (DoDraw's switch)
enum : uint8_t {
    kEffectAddColorMultiplyAndLerpYRB = 0x02,
    kEffectEditorOutline = 0x10,
    kEffectMultiplyAndLerpYRB = 0x1b,
    kEffectYUVA = 0x26,
};
static const uint32_t kCalcCameraStart[4] = {0xd0002089, 0x912f3129, 0xd1003128, 0x2d550520};
static const uint32_t kDoDrawBinkCall = 0x97fb8b46;  // the bl itself, to check we have the right return address
static const uint32_t kGetShaderEffectStart[4] = {0xa9be4ff4, 0xa9017bfd, 0x910043fd, 0xaa0003f3};

typedef void (*CalcCameraFn)(void);
typedef void (*SetFloatFn)(uint32_t guid, float);
typedef void (*SetFloat2Fn)(uint32_t guid, float, float);
typedef void (*SetFloat4Fn)(uint32_t guid, float, float, float, float);
typedef uint8_t (*GetShaderEffectFn)(uint32_t name);
CalcCameraFn gOrigCalcCamera __asm__("_enginepatch_orig_calc_camera");
uintptr_t gBinkCalcCameraRet __asm__("_enginepatch_bink_calc_camera_ret");
static GetShaderEffectFn gOrigGetShaderEffect;
static bool gOutlineBinkLoaded;    // OutlineBink.shader went into EditorOutline's slot
static const char kOutlineBinkName[] = "ShaderEffectType::OutlineBink";
static uint32_t gBinkShadersSeen;  // bit per mShader value seen in the Bink case, for the log
static int gBinkOutlinesLogged;
// ENGINEPATCH_BINK_TEST=flash:RRGGBBAA or outline:RRGGBBAA: treat every plain Bink draw as a flash / an outline.
static uint8_t gBinkTestShader;
static uint32_t gBinkTestColor;

static uint8_t my_get_shader_effect(uint32_t name) {
    const char *s = *(const char *const *)G(kGStringBuffer) + name;
    if (strcmp(s, kOutlineBinkName + 18) == 0) {
        if (!gOutlineBinkLoaded) logf_("bink outlines: OutlineBink.shader loads into EditorOutline's slot");
        gOutlineBinkLoaded = true;
        return kEffectEditorOutline;
    }
    return gOrigGetShaderEffect(name);
}

void bink_calc_camera(const uint8_t *drawable, const uint8_t *ext, uint8_t *mesh, void *alpha)
    __asm__("_enginepatch_bink_calc_camera");
void bink_calc_camera(const uint8_t *drawable, const uint8_t *ext, uint8_t *mesh, void *alpha) {
    uint8_t shader = drawable[0x98];
    uint8_t *effect = G(kRecordEffect);
    bool movie = *(void *const *)(drawable + 0x120) != NULL;
    if (shader < 32 && !(gBinkShadersSeen & (1u << shader))) {
        gBinkShadersSeen |= 1u << shader;
        logf_("bink draw: first with mShader %u (movie %d, effect %#x)", shader, movie, *effect);
    }
    if (gBinkTestShader && shader == 0) shader = gBinkTestShader;
    bool ours = movie && *effect == kEffectYUVA;
    bool flash = ours && (shader == kShaderFlasher || shader == kShaderFlasherAddColor);
    bool outline = ours && shader == kShaderOutline && gOutlineBinkLoaded;
    if (flash) *effect = shader == kShaderFlasher ? kEffectMultiplyAndLerpYRB : kEffectAddColorMultiplyAndLerpYRB;
    if (outline) {
        void **texture = (void **)(mesh + 0x30);
        if (gBinkOutlinesLogged < 3) {
            gBinkOutlinesLogged++;
            logf_("bink outline: mesh %p texture %p -> alpha plane %p", (void *)mesh, *texture, alpha);
        }
        if (!gBinkTestShader) *texture = alpha;  // the test keeps the luma plane: the menu movie's alpha has no edges
        *effect = kEffectEditorOutline;
    }
    gOrigCalcCamera();
    if (flash) {
        uint32_t c = gBinkTestShader ? gBinkTestColor : *(const uint32_t *)(ext + 0x2c);
        ((SetFloat4Fn)G(kSetResourceDataFloat4))(*(const uint32_t *)G(kLerpColorGuid), (c & 0xff) / 255.0f,
                                                 ((c >> 8) & 0xff) / 255.0f, ((c >> 16) & 0xff) / 255.0f,
                                                 (c >> 24) / 255.0f);
    }
    if (outline) {
        const float *f = (const float *)(ext + 0x20);  // threshold, then the step size's x and y
        float threshold = f[0], step_x = f[1], step_y = f[2];
        if (gBinkTestShader) threshold = 0.5f, step_x = step_y = 0.004f;
        ((SetFloatFn)G(kSetResourceDataFloat))(*(const uint32_t *)G(kOutlineThresholdGuid), threshold);
        ((SetFloat2Fn)G(kSetResourceDataFloat2))(*(const uint32_t *)G(kStepSizeGuid), step_x, step_y);
    }
}

// Calls from anywhere else go straight to the original.
__attribute__((naked)) static void calc_camera_hook(void) {
    __asm__ volatile(
        "adrp x16, _enginepatch_bink_calc_camera_ret@PAGE\n"
        "ldr x16, [x16, _enginepatch_bink_calc_camera_ret@PAGEOFF]\n"
        "cmp x30, x16\n"
        "b.eq 1f\n"
        "adrp x16, _enginepatch_orig_calc_camera@PAGE\n"
        "ldr x16, [x16, _enginepatch_orig_calc_camera@PAGEOFF]\n"
        "br x16\n"
        "1:\n"
        "stp x29, x30, [sp, #-16]!\n"
        "mov x29, sp\n"
        "mov x0, x21\n"
        "mov x1, x20\n"
        "mov x2, x19\n"
        "mov x3, x25\n"
        "bl _enginepatch_bink_calc_camera\n"
        "ldp x29, x30, [sp], #16\n"
        "ret\n");
}

static void install_bink_rendering(void) {
    if (getenv("ENGINEPATCH_NO_BINK")) {
        logf_("bink flashes/outlines: disabled (ENGINEPATCH_NO_BINK)");
        return;
    }
    if (memcmp((const void *)G(kCalcCamera), kCalcCameraStart, sizeof kCalcCameraStart) != 0 ||
        *(const uint32_t *)G(kDoDrawBinkCalcCameraRet - 4) != kDoDrawBinkCall ||
        memcmp((const void *)G(kGetShaderEffectFromName), kGetShaderEffectStart, sizeof kGetShaderEffectStart) != 0) {
        logf_("bink flashes/outlines: NOT installed (unexpected code)");
        return;
    }
    // CalculateCamera's first instruction is adrp (PC-relative), so its trampoline loads that page as a literal
    // instead, then runs the next three instructions and jumps back to the original + 16.
    uint32_t *t = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (t == MAP_FAILED) return;
    t[0] = 0x58000109;  // ldr x9, #32
    memcpy(&t[1], &kCalcCameraStart[1], 12);
    t[4] = 0x58000050;  // ldr x16, #8
    t[5] = 0xd61f0200;  // br x16
    uint64_t back = (uintptr_t)G(kCalcCamera) + 16, page = (uintptr_t)G(kCalcCameraPage);
    memcpy(&t[6], &back, 8);
    memcpy(&t[8], &page, 8);
    if (mprotect(t, 16384, PROT_READ | PROT_EXEC) != 0) return;
    sys_icache_invalidate(t, 40);
    gOrigCalcCamera = (CalcCameraFn)t;
    gOrigGetShaderEffect = (GetShaderEffectFn)make_trampoline((uintptr_t)G(kGetShaderEffectFromName));
    if (!gOrigGetShaderEffect) return;

    const char *test = getenv("ENGINEPATCH_BINK_TEST");
    if (test) {
        const char *colon = strchr(test, ':');
        uint32_t rgba = colon ? (uint32_t)strtoul(colon + 1, NULL, 16) : 0xff000080;
        gBinkTestColor = __builtin_bswap32(rgba);  // RRGGBBAA -> the engine's byte order (R in the low byte)
        gBinkTestShader = strncmp(test, "outline", 7) == 0 ? kShaderOutline : kShaderFlasher;
        logf_("bink: test mode, every plain Bink draw is drawn as a %s (%08x)",
              gBinkTestShader == kShaderOutline ? "outline" : "flash", rgba);
    }
    gBinkCalcCameraRet = (uintptr_t)G(kDoDrawBinkCalcCameraRet);
    const char **editor_outline = (const char **)G(kEffectNames) + kEffectEditorOutline;
    bool ok = redirect((uintptr_t)G(kGetShaderEffectFromName), (void *)my_get_shader_effect) &&
              patch_pointer((uintptr_t)editor_outline, G(kEditorOutlineName), kOutlineBinkName) &&
              redirect((uintptr_t)G(kCalcCamera), (void *)calc_camera_hook);
    logf_("bink flashes/outlines: %s", ok ? "installed" : "FAILED");
}

// ---- 2D outlines (AddOutline / RemoveOutline) ----

// The Mac engine's ScriptAction::AddOutline only sets each thing's outline colour (Thing +0x1cc), which only 3D models
// draw. Sprites and Bink-animated things (all of Hades 1's enemies) need an OutlineSystem request; without one, the
// mod's elite enemies get no yellow outline. Hell2Modding's sprite_outline.cpp replaces AddOutline/RemoveOutline to
// queue and remove those requests, and we do the same. The OutlineSystem itself (World +0x50) is vanilla and works:
// World::Update moves requests (+0x68) into the overlay list (+0x50) or the inline map (+0x98) and expires them.
// The originals also have a bug we avoid: their Ids loop reads Ids[1] forever (the game only ever passes Id).
//
// OutlineSystem: pthread mutex (+0x0, guards the requests), mFulfillingRequests (+0x48), eastl vectors of OutlineInfo
// (0x28 bytes) at +0x50 (overlays) and +0x68 (requests), an eastl hash map Thing* -> OutlineInfo at +0x98 (buckets
// +0xa0, bucket count +0xa8; node: key +0x0, info +0x8, next +0x30). Vectors grow with plain malloc/free, as the
// engine's own OutlineSystem::Add does.
//
// HighlightTopAnimOnly (a few Hades 1 enemies) outlines only the innermost child animation: Hell2Modding hooks
// Thing::DrawOutline for it. Here that's inlined into OutlineSystem::DrawOutline, so for those things we point
// pAnim at the innermost child for the call.
enum : uintptr_t {
    kAddOutline = 0x100282da4,               // sgg::ScriptAction::AddOutline(ScriptArgs&)
    kRemoveOutline = 0x1002830d4,            // sgg::ScriptAction::RemoveOutline(ScriptArgs&)
    kOutlineDraw = 0x100189c50,              // sgg::OutlineSystem::DrawOutline(IRenderComponent*)
    kScriptArgsGetColor = 0x100188d74,       // sgg::ScriptArgs::GetColor() const
    kScriptArgsFloat = 0x100188f90,          // sgg::ScriptArgs::Float(char const*, float) const
    kScriptArgsBool = 0x100188ed4,           // sgg::ScriptArgs::Bool(char const*, bool) const
    kLuaTableGetLong = 0x100351de0,          // LuaTable::GetByRef<long>(char const*, long&) const
    kLuaTableGetTable = 0x100351d04,         // LuaTable::GetByRef<LuaTable>(char const*, LuaTable&) const
    kLuaTableGetLongAt = 0x1003520cc,        // LuaTable::GetByRef<long>(int, long&): optimised to (L, ref, i, out)
    kLuaTableDtor = 0x10034f9f0,             // LuaTable::~LuaTable()
    kWorldPtr = 0x10511eaa8,                 // sgg::world
    kGetActiveThing = 0x100258b70,           // sgg::World::GetActiveThing(int)
    kThingHasModelAnimation = 0x1002bfc10,   // sgg::Thing::HasModelAnimation() const
    kWorldOnDisposed = 0x10025323c,          // sgg::World::OnDisposed(IRenderComponent*)
};
static const uint32_t kAddOutlineStart[4] = {0xd10143ff, 0xa90257f6, 0xa9034ff4, 0xa9047bfd};
static const uint32_t kRemoveOutlineStart[4] = {0xd10143ff, 0xa90257f6, 0xa9034ff4, 0xa9047bfd};
static const uint32_t kOnDisposedStart[4] = {0xa9ba6ffc, 0xa90167fa, 0xa9025ff8, 0xa90357f6};
static const uint32_t kOutlineDrawStart[4] = {0xb4000ca1, 0xb9400828, 0x52800229, 0x6a28013f};

struct LuaTableRef {  // LuaTable: lua_State* and a registry reference
    void *state;
    int32_t ref;
    uint32_t pad;
    uint64_t spare[2];
};
struct OutlineInfo {
    bool as_overlay, all_animations, is_infinite;
    uint8_t pad;
    uint32_t color;
    float opacity, duration, thickness, threshold, fade_in_duration, fade_in_time;
    void *thing;
};
_Static_assert(sizeof(struct OutlineInfo) == 0x28, "OutlineInfo");
struct InfoVector {
    struct OutlineInfo *begin, *end, *cap;
};

typedef uint32_t (*GetColorFn)(void *args);
typedef float (*ArgFloatFn)(void *args, const char *name, float dflt);
typedef bool (*ArgBoolFn)(void *args, const char *name, bool dflt);
typedef bool (*GetLongFn)(void *table, const char *name, long *out);
typedef bool (*GetTableFn)(void *table, const char *name, struct LuaTableRef *out);
typedef bool (*GetLongAtFn)(void *state, int32_t ref, int index, long *out);
typedef void (*LuaTableDtorFn)(struct LuaTableRef *);
typedef uint8_t *(*GetActiveThingFn)(void *world, int id);
typedef bool (*HasModelAnimationFn)(const void *thing);
typedef void (*OutlineDrawFn)(void *system, uint8_t *component);
typedef void (*OnDisposedFn)(void *world, void *component);

static OutlineDrawFn gOrigOutlineDraw;
static OnDisposedFn gOrigOnDisposed;
// Things with HighlightTopAnimOnly. Few at a time; written by script actions, read while drawing.
enum { kMaxTopAnimOnly = 64 };
static void *gTopAnimOnly[kMaxTopAnimOnly];
static pthread_mutex_t gTopAnimOnlyLock = PTHREAD_MUTEX_INITIALIZER;
static int gOutlineRequestsLogged;

static void set_top_anim_only(void *thing, bool on) {
    pthread_mutex_lock(&gTopAnimOnlyLock);
    int free_slot = -1, found = -1;
    for (int i = 0; i < kMaxTopAnimOnly; i++) {
        if (gTopAnimOnly[i] == thing) found = i;
        else if (!gTopAnimOnly[i] && free_slot < 0) free_slot = i;
    }
    if (on && found < 0 && free_slot >= 0) gTopAnimOnly[free_slot] = thing;
    if (!on && found >= 0) gTopAnimOnly[found] = NULL;
    pthread_mutex_unlock(&gTopAnimOnlyLock);
}

// The things an Id = n or Ids = {...} argument names, as the originals read them (but reading every Ids entry).
static int script_ids(void *args, long *ids, int max) {
    long id;
    if (((GetLongFn)G(kLuaTableGetLong))(args, "Id", &id)) {
        ids[0] = id;
        return 1;
    }
    struct LuaTableRef table = {0};
    int n = 0;
    if (((GetTableFn)G(kLuaTableGetTable))(args, "Ids", &table))
        while (n < max && ((GetLongAtFn)G(kLuaTableGetLongAt))(table.state, table.ref, n + 1, &id)) ids[n++] = id;
    ((LuaTableDtorFn)G(kLuaTableDtor))(&table);
    return n;
}

static bool is_3d(const uint8_t *thing) {
    const uint8_t *data = *(const uint8_t *const *)(thing + 0xa0);
    return *(const uint32_t *)(thing + 0x230) != 0 || (data && *(const uint32_t *)(data + 0x4c) != 0) ||
           ((HasModelAnimationFn)G(kThingHasModelAnimation))(thing);
}

static void push_request(struct InfoVector *v, const struct OutlineInfo *info) {
    for (struct OutlineInfo *e = v->begin; e != v->end; e++)
        if (e->thing == info->thing) {
            *e = *info;
            return;
        }
    if (v->end == v->cap) {
        size_t n = (size_t)(v->end - v->begin), cap = n ? n * 2 : 4;
        struct OutlineInfo *grown = malloc(cap * sizeof *grown);
        if (!grown) return;
        if (n) memcpy(grown, v->begin, n * sizeof *grown);
        free(v->begin);
        v->begin = grown;
        v->end = grown + n;
        v->cap = grown + cap;
    }
    *v->end++ = *info;
}

static void my_add_outline(void *args) {
    uint32_t color = ((GetColorFn)G(kScriptArgsGetColor))(args);
    if (color == 0) color = 0xffffffff;
    ArgFloatFn f = (ArgFloatFn)G(kScriptArgsFloat);
    ArgBoolFn b = (ArgBoolFn)G(kScriptArgsBool);
    struct OutlineInfo info = {
        .as_overlay = b(args, "AsOverlay", false),
        .all_animations = b(args, "AllAnimations", false),
        .color = color,
        .opacity = f(args, "Opacity", 0.0f),
        .duration = f(args, "Duration", -1.0f),
        .thickness = f(args, "Thickness", 0.0f),
        .threshold = f(args, "Threshold", 0.0f),
        .fade_in_duration = f(args, "FadeInDuration", -1.0f),
    };
    info.is_infinite = info.duration < 0.0f;
    bool top_anim_only = b(args, "HighlightTopAnimOnly", false);
    long ids[256];
    int n = script_ids(args, ids, 256);
    void *world = *(void **)G(kWorldPtr);
    if (!world) return;
    uint8_t *system = *(uint8_t **)((uint8_t *)world + 0x50);
    for (int i = 0; i < n; i++) {
        uint8_t *thing = ((GetActiveThingFn)G(kGetActiveThing))(world, (int)ids[i]);
        if (!thing) continue;
        *(uint32_t *)(thing + 0x1cc) = color;  // what the original does; 3D models draw from this
        if (is_3d(thing)) {
            set_top_anim_only(thing, false);
            continue;
        }
        set_top_anim_only(thing, top_anim_only);
        if (!system || system[0x48]) continue;  // mFulfillingRequests
        struct InfoVector *overlays = (struct InfoVector *)(system + 0x50);
        if (overlays->end - overlays->begin >= 16) continue;  // the engine's own limit (OutlineSystem::Add)
        info.thing = thing;
        pthread_mutex_lock((pthread_mutex_t *)system);
        push_request((struct InfoVector *)(system + 0x68), &info);
        pthread_mutex_unlock((pthread_mutex_t *)system);
        if (gOutlineRequestsLogged < 5) {
            gOutlineRequestsLogged++;
            logf_("2D outline: request for thing %ld (color %08x, thickness %.1f, threshold %.2f, duration %.1f%s)",
                  ids[i], color, info.thickness, info.threshold, info.duration, top_anim_only ? ", top anim only" : "");
        }
    }
}

static void my_remove_outline(void *args) {
    long ids[256];
    int n = script_ids(args, ids, 256);
    void *world = *(void **)G(kWorldPtr);
    if (!world) return;
    uint8_t *system = *(uint8_t **)((uint8_t *)world + 0x50);
    for (int i = 0; i < n; i++) {
        uint8_t *thing = ((GetActiveThingFn)G(kGetActiveThing))(world, (int)ids[i]);
        if (!thing) continue;
        *(uint32_t *)(thing + 0x1cc) = 0xff000000;
        set_top_anim_only(thing, false);
        if (!system) continue;
        // Pending requests: drop them.
        pthread_mutex_lock((pthread_mutex_t *)system);
        struct InfoVector *requests = (struct InfoVector *)(system + 0x68);
        for (struct OutlineInfo *e = requests->begin; e < requests->end;)
            if (e->thing == thing) *e = *--requests->end;
            else e++;
        pthread_mutex_unlock((pthread_mutex_t *)system);
        // Active ones: make them expire, so World::Update removes them on its next pass.
        struct InfoVector *overlays = (struct InfoVector *)(system + 0x50);
        for (struct OutlineInfo *e = overlays->begin; e != overlays->end; e++)
            if (e->thing == thing) e->is_infinite = false, e->duration = -1.0f;
        uint8_t **buckets = *(uint8_t ***)(system + 0xa0);
        uint32_t bucket_count = *(uint32_t *)(system + 0xa8);
        for (uint32_t bkt = 0; buckets && bkt < bucket_count; bkt++)
            for (uint8_t *node = buckets[bkt]; node; node = *(uint8_t **)(node + 0x30))
                if (*(void **)node == thing) {
                    struct OutlineInfo *e = (struct OutlineInfo *)(node + 0x8);
                    e->is_infinite = false, e->duration = -1.0f;
                }
        thing[0x20] = 0;  // mHasOutline
    }
}

static void my_outline_draw(void *system, uint8_t *component) {
    if (!component) return;
    bool top = false;
    pthread_mutex_lock(&gTopAnimOnlyLock);
    for (int i = 0; i < kMaxTopAnimOnly; i++)
        if (gTopAnimOnly[i] == component) top = true;
    pthread_mutex_unlock(&gTopAnimOnlyLock);
    uint8_t **anim = (uint8_t **)(component + 0x110);
    uint8_t *saved = *anim;
    if (top && saved) {
        uint8_t *inner = saved;
        while (*(uint8_t **)(inner + 0xa8)) inner = *(uint8_t **)(inner + 0xa8);  // pChildAnimation
        *anim = inner;
    }
    gOrigOutlineDraw(system, component);
    *anim = saved;
}

// A disposed thing's address can be reused by a new one.
static void my_on_disposed(void *world, void *component) {
    set_top_anim_only(component, false);
    gOrigOnDisposed(world, component);
}

static void install_sprite_outlines(void) {
    if (getenv("ENGINEPATCH_NO_SPRITE_OUTLINE")) {
        logf_("2D outlines: disabled (ENGINEPATCH_NO_SPRITE_OUTLINE)");
        return;
    }
    if (memcmp((const void *)G(kAddOutline), kAddOutlineStart, sizeof kAddOutlineStart) != 0 ||
        memcmp((const void *)G(kRemoveOutline), kRemoveOutlineStart, sizeof kRemoveOutlineStart) != 0 ||
        memcmp((const void *)G(kOutlineDraw), kOutlineDrawStart, sizeof kOutlineDrawStart) != 0 ||
        memcmp((const void *)G(kWorldOnDisposed), kOnDisposedStart, sizeof kOnDisposedStart) != 0) {
        logf_("2D outlines: NOT installed (unexpected code)");
        return;
    }
    // DrawOutline starts with cbz x1 (PC-relative); my_outline_draw does that check, so the trampoline runs the next
    // three instructions and continues at the original + 16.
    uint32_t *t = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (t == MAP_FAILED) return;
    memcpy(t, &kOutlineDrawStart[1], 12);
    t[3] = 0x58000050;  // ldr x16, #8
    t[4] = 0xd61f0200;  // br x16
    uint64_t back = (uintptr_t)G(kOutlineDraw) + 16;
    memcpy(&t[5], &back, 8);
    if (mprotect(t, 16384, PROT_READ | PROT_EXEC) != 0) return;
    sys_icache_invalidate(t, 28);
    gOrigOutlineDraw = (OutlineDrawFn)t;
    gOrigOnDisposed = (OnDisposedFn)make_trampoline((uintptr_t)G(kWorldOnDisposed));
    if (!gOrigOnDisposed) return;
    bool ok = redirect((uintptr_t)G(kAddOutline), (void *)my_add_outline) &&
              redirect((uintptr_t)G(kWorldOnDisposed), (void *)my_on_disposed) &&
              redirect((uintptr_t)G(kRemoveOutline), (void *)my_remove_outline) &&
              redirect((uintptr_t)G(kOutlineDraw), (void *)my_outline_draw);
    logf_("2D outlines: %s", ok ? "installed" : "FAILED");
}

// ---- tethers (rom.tethers) ----

// Hades 1 tied some units to others: the Hydra's neck segments, the crystals around crystal enemies. Hades II's engine
// keeps the PhysicsComponent tether fields but no code uses them, so Hell2Modding added rom.tethers (tethers.cpp) and
// the mod calls rom.tethers.add. This is that file ported: the same solver, run from the same engine functions.
// - PhysicsSystem::UpdateThing (per thing per tick): once per tick, drop dead links and run the chain solver; for an
//   elastic source, its spring step; after a chained thing moves, the chain solver again.
// - PhysicsSystem::OfInterest: elastic sources must stay in the physics system even when at rest. Its 4th instruction
//   is a branch, so instead of a trampoline this is a copy of the vanilla function plus the tether check.
// - Unit::ApplyShift: clamps elastic sources to their distance as they move.
// - World::Reset (every map change): Thing ids restart, so all tethers are dropped.
// - Lua: luaL_openlibs is followed by a global EnginepatchTethers = { add, remove, remove_all, clear_all }, which the
//   modloader installs as rom.tethers.
// Thing::ShiftLocation (Windows) is inlined away on Mac; SetLocation(mLocation + delta) is the same.
// Offsets match Windows (checked in PhysicsSystem::OfInterest/UpdateThing and Thing::GetZLocation): Thing mId +0x48,
// mZLocation +0x54, mLocation +0x70, pPhysics +0xb8; PhysicsComponent mIgnoreGravity +0x35, mGravity +0x3c,
// mVelocity +0x48.
enum : uintptr_t {
    kPhysicsOfInterest = 0x10021a36c,   // sgg::PhysicsSystem::OfInterest(Thing*)
    kPhysicsUpdateThing = 0x10021a3cc,  // sgg::PhysicsSystem::UpdateThing(Thing*, float)
    kUnitApplyShift = 0x100365c20,      // sgg::Unit::ApplyShift(Vector2, Vector2, bool)
    kWorldReset = 0x100251228,          // sgg::World::Reset(bool)
    kThingAddComponent = 0x1002c54d8,   // sgg::Thing::AddComponent(ThingComponent*)
    kThingSetLocation = 0x1002c0b00,    // sgg::Thing::SetLocation(Vector2)
    kLuaLOpenLibs = 0x10002cb50,
    kLuaCreateTable = 0x100014fe0,
    kLuaPushBoolean = 0x100014dc4,
    kLuaPushCClosure = 0x100014cfc,
    kLuaSetField = 0x100015214,
    kLuaSetGlobal = 0x100015148,
    kLuaToIntegerX = 0x1000147d0,
    kLuaToNumberX = 0x100014770,
    kLuaType = 0x100014538,
};
static const uint32_t kOfInterestCode[4] = {0xf9405c28, 0xbd404100, 0x1e202008, 0x540001cc};
static const uint32_t kUpdateThingStart[4] = {0xd101c3ff, 0x6d012beb, 0x6d0223e9, 0xa9035ff8};
static const uint32_t kApplyShiftStart[4] = {0x6db63bef, 0x6d0133ed, 0x6d022beb, 0x6d0323e9};
static const uint32_t kWorldResetStart[4] = {0xd10403ff, 0x6d0923e9, 0xa90a6ffc, 0xa90b67fa};
static const uint32_t kOpenLibsStart[4] = {0xa9be4ff4, 0xa9017bfd, 0x910043fd, 0xaa0003f3};

typedef struct {
    float x, y;
} Vec2;
#define T_ID(t) (*(int32_t *)((uint8_t *)(t) + 0x48))
#define T_Z(t) (*(float *)((uint8_t *)(t) + 0x54))
#define T_LOC(t) (*(Vec2 *)((uint8_t *)(t) + 0x70))
#define T_PHYS(t) (*(uint8_t **)((uint8_t *)(t) + 0xb8))
#define PC_GRAVITY(pc) (*(float *)((pc) + 0x3c))
#define PC_VEL(pc) (*(Vec2 *)((pc) + 0x48))

enum { kMaxTethered = 512, kMaxLinks = 8, kMaxFrom = 16 };
static const float kMinDistance = 0.001f, kElasticDeadband = 0.5f, kElasticSibling = 0.3f, kElasticForce = 2.0f,
                   kRestingRatio = 0.65f, kCascadeBase = 0.5f, kCascadeScale = 0.45f, kZTrackingSpeed = 30.0f,
                   kReducedGravity = 200.0f, kStraightenSpeed = 0.5f, kDefaultRetract = 500.0f,
                   kMaxChainDt = 1.0f / 30.0f;

struct TetherLink {
    int target;
    float distance, elasticity, retract_speed, track_z;
};
struct TetherData {
    int id, nlinks, nfrom;
    struct TetherLink links[kMaxLinks];
    int from[kMaxFrom];
};
static struct TetherData gTethers[kMaxTethered];
static int gTetherCount;
static pthread_mutex_t gTetherLock;
static int gTetherLogged;

typedef char (*UpdateThingFn)(void *system, void *thing, float dt);
typedef bool (*ApplyShiftFn)(void *unit, Vec2 destination, Vec2 shift, bool check_anim);
typedef void (*WorldResetFn)(void *world, bool reset_time);
typedef void (*OpenLibsFn)(void *L);
typedef void (*SetLocationFn)(void *thing, Vec2 location);
typedef void (*AddComponentFn)(void *thing, void *component);
static UpdateThingFn gOrigUpdateThing;
static ApplyShiftFn gOrigApplyShift;
static WorldResetFn gOrigWorldReset;
static OpenLibsFn gOrigOpenLibs;

static void *tether_thing(int id) {
    void *world = *(void **)G(kWorldPtr);
    return world ? ((GetActiveThingFn)G(kGetActiveThing))(world, id) : NULL;
}

static struct TetherData *tether_data(int id) {
    for (int i = 0; i < gTetherCount; i++)
        if (gTethers[i].id == id) return &gTethers[i];
    return NULL;
}

static struct TetherData *tether_data_add(int id) {
    struct TetherData *d = tether_data(id);
    if (d || gTetherCount == kMaxTethered) return d;
    d = &gTethers[gTetherCount++];
    memset(d, 0, sizeof *d);
    d->id = id;
    return d;
}

static void tether_shift(void *thing, float dx, float dy) {
    if (!isfinite(dx) || !isfinite(dy)) return;
    Vec2 loc = T_LOC(thing);
    loc.x += dx, loc.y += dy;
    ((SetLocationFn)G(kThingSetLocation))(thing, loc);
}

static void drop_link(struct TetherData *d, int target) {
    for (int i = 0; i < d->nlinks;)
        if (d->links[i].target == target) d->links[i] = d->links[--d->nlinks];
        else i++;
}

static void drop_from(struct TetherData *d, int source) {
    for (int i = 0; i < d->nfrom;)
        if (d->from[i] == source) d->from[i] = d->from[--d->nfrom];
        else i++;
}

static void remove_all_for(int id) {
    struct TetherData *d = tether_data(id);
    if (!d) return;
    for (int i = 0; i < d->nlinks; i++) {
        struct TetherData *t = tether_data(d->links[i].target);
        if (t) drop_from(t, id);
    }
    for (int i = 0; i < d->nfrom; i++) {
        struct TetherData *src = tether_data(d->from[i]);
        if (src) drop_link(src, id);
    }
    *d = gTethers[--gTetherCount];
}

static void cleanup_stale_tethers(void) {
    for (int i = 0; i < gTetherCount;) {
        struct TetherData *d = &gTethers[i];
        if (!tether_thing(d->id)) {
            remove_all_for(d->id);  // moves the last entry into slot i
            continue;
        }
        for (int k = 0; k < d->nlinks;)
            if (!tether_thing(d->links[k].target)) d->links[k] = d->links[--d->nlinks];
            else k++;
        for (int k = 0; k < d->nfrom;)
            if (!tether_thing(d->from[k])) d->from[k] = d->from[--d->nfrom];
            else k++;
        i++;
    }
}

static void update_all_tethers(float dt, bool chain_only, int elastic_source) {
    float elastic_dt = dt;
    if (dt > kMaxChainDt) dt = kMaxChainDt;
    for (int i = 0; i < gTetherCount; i++) {
        struct TetherData *data = &gTethers[i];
        if (data->nlinks == 0) continue;
        uint8_t *thing = tether_thing(data->id);
        if (!thing) continue;
        for (int k = 0; k < data->nlinks; k++) {
            struct TetherLink *link = &data->links[k];
            uint8_t *target = tether_thing(link->target);
            if (!target) continue;
            float dx = T_LOC(target).x - T_LOC(thing).x, dy = T_LOC(target).y - T_LOC(thing).y;
            float dist_sq = dx * dx + dy * dy, dist = dist_sq > 0.0f ? sqrtf(dist_sq) : 0.0f;
            if (!isfinite(dist_sq)) continue;
            if (link->elasticity > 0.0f) {
                // Elastic: Hades 1's constant-force spring.
                if (chain_only || data->id != elastic_source) continue;
                uint8_t *pc = T_PHYS(thing);
                if (!pc) continue;
                float ideal_x = T_LOC(target).x, ideal_y = T_LOC(target).y;
                if (dist >= kMinDistance) {
                    ideal_x += (T_LOC(thing).x - T_LOC(target).x) / dist * link->distance;
                    ideal_y += (T_LOC(thing).y - T_LOC(target).y) / dist * link->distance;
                }
                struct TetherData *td = tether_data(link->target);
                for (int s = 0; td && s < td->nfrom; s++) {
                    if (td->from[s] == data->id) continue;
                    uint8_t *sibling = tether_thing(td->from[s]);
                    if (!sibling) continue;
                    float sx = T_LOC(thing).x - T_LOC(sibling).x, sy = T_LOC(thing).y - T_LOC(sibling).y;
                    float sd = sqrtf(sx * sx + sy * sy);
                    if (sd >= kMinDistance) {
                        float separation = link->distance * kElasticSibling;
                        ideal_x += sx / sd * separation;
                        ideal_y += sy / sd * separation;
                    }
                }
                float diff_x = ideal_x - T_LOC(thing).x, diff_y = ideal_y - T_LOC(thing).y;
                float diff = sqrtf(diff_x * diff_x + diff_y * diff_y);
                if (diff > link->distance * kElasticDeadband) {
                    float delta_speed = link->elasticity * kElasticForce * elastic_dt;
                    Vec2 v = PC_VEL(pc);
                    Vec2 nv = {v.x + diff_x / diff * delta_speed, v.y + diff_y / diff * delta_speed};
                    float old_speed = sqrtf(v.x * v.x + v.y * v.y);
                    float cap = fmaxf(link->elasticity, fmaxf(delta_speed, old_speed));
                    float nv_sq = nv.x * nv.x + nv.y * nv.y;
                    if (nv_sq > cap * cap) {
                        float scale = cap / sqrtf(nv_sq);
                        nv.x *= scale, nv.y *= scale;
                    }
                    PC_VEL(pc) = nv;
                }
            } else {
                if (!chain_only) continue;
                if (link->retract_speed <= 0.0f && link->track_z <= 0.0f) {
                    // Passive anchor: hard clamp only.
                    if (dist > link->distance) {
                        float over = dist - link->distance;
                        tether_shift(thing, dx / dist * over, dy / dist * over);
                    }
                    continue;
                }
                if (dist < kMinDistance) continue;
                float nx = dx / dist, ny = dy / dist;
                if (dist > link->distance) {
                    // Hard clamp, and pull the chain target back part of the way (less the further out).
                    float over = dist - link->distance;
                    if (isfinite(over)) {
                        tether_shift(thing, nx * over, ny * over);
                        float cascade = kCascadeBase + kCascadeScale * (link->distance / dist);
                        tether_shift(target, -nx * over * cascade, -ny * over * cascade);
                    }
                } else if (dist > link->distance * kRestingRatio) {
                    float pull = fminf(dist, link->retract_speed * dt);
                    tether_shift(thing, nx * pull, ny * pull);
                }
            }
        }
        if (!chain_only) continue;
        uint8_t *pred = data->nfrom ? tether_thing(data->from[0]) : NULL;
        if (!pred) continue;
        // Z tracking: follow the predecessor's height.
        float track_z = 0.0f;
        for (int k = 0; k < data->nlinks; k++)
            if (data->links[k].track_z > track_z) track_z = data->links[k].track_z;
        if (track_z > 0.0f) {
            float dz = T_Z(pred) - T_Z(thing), adz = fabsf(dz);
            float step = adz * track_z * kZTrackingSpeed * dt;
            if (adz > kMinDistance) T_Z(thing) += adz < step ? dz : (dz > 0 ? step : -step);
            if (T_PHYS(thing)) PC_GRAVITY(T_PHYS(thing)) = kReducedGravity;
        }
        // Predecessor pull: spreads out stacked segments.
        float fdx = T_LOC(pred).x - T_LOC(thing).x, fdy = T_LOC(pred).y - T_LOC(thing).y;
        float fdist = sqrtf(fdx * fdx + fdy * fdy);
        if (fdist > 1.0f && isfinite(fdist)) {
            struct TetherData *fd = tether_data(data->from[0]);
            float link_dist = 0.0f, link_retract = kDefaultRetract;
            for (int k = 0; fd && k < fd->nlinks; k++)
                if (fd->links[k].target == data->id) {
                    link_dist = fd->links[k].distance;
                    link_retract = fd->links[k].retract_speed;
                    break;
                }
            if (link_dist > 0.0f && fdist > link_dist * kRestingRatio && link_retract > 0.0f) {
                float pull = fminf(fdist, link_retract * dt);
                tether_shift(thing, fdx / fdist * pull, fdy / fdist * pull);
            }
        }
        // Straightening: toward the midpoint of both neighbours.
        uint8_t *chain_target = NULL;
        float max_retract = 0.0f;
        for (int k = 0; k < data->nlinks; k++)
            if (data->links[k].retract_speed > 0.0f || data->links[k].track_z > 0.0f) {
                chain_target = tether_thing(data->links[k].target);
                max_retract = data->links[k].retract_speed;
                break;
            }
        if (chain_target && max_retract > 0.0f) {
            float sdx = (T_LOC(pred).x + T_LOC(chain_target).x) * 0.5f - T_LOC(thing).x;
            float sdy = (T_LOC(pred).y + T_LOC(chain_target).y) * 0.5f - T_LOC(thing).y;
            float sdist = sqrtf(sdx * sdx + sdy * sdy);
            if (sdist > 1.0f && isfinite(sdist)) {
                float pull = fminf(sdist, max_retract * dt * kStraightenSpeed);
                tether_shift(thing, sdx / sdist * pull, sdy / sdist * pull);
            }
        }
    }
}

static bool vanilla_of_interest(uint8_t *thing) {
    uint8_t *pc = T_PHYS(thing);
    if (*(float *)(pc + 0x40) > 0.0f) return true;
    if (!(*(float *)(pc + 0x48) == *(float *)(pc + 0x28) && *(float *)(pc + 0x4c) == *(float *)(pc + 0x2c)))
        return true;
    if (*(float *)(pc + 0x44) != 0.0f) return true;
    uint8_t *owner = *(uint8_t **)(pc + 0x8);
    uint8_t *data = *(uint8_t **)(owner + 0xa0);
    return T_Z(owner) > (data ? *(float *)(data + 0x9c) : 0.0f);
}

static bool my_of_interest(void *system, uint8_t *thing) {
    (void)system;
    if (vanilla_of_interest(thing)) return true;
    pthread_mutex_lock(&gTetherLock);
    bool elastic = false;
    struct TetherData *d = tether_data(T_ID(thing));
    for (int k = 0; d && k < d->nlinks; k++)
        if (d->links[k].elasticity > 0.0f) elastic = true;
    pthread_mutex_unlock(&gTetherLock);
    return elastic;
}

static char my_update_thing(void *system, uint8_t *thing, float dt) {
    char result = gOrigUpdateThing(system, thing, dt);
    pthread_mutex_lock(&gTetherLock);
    if (gTetherCount) {
        // Once per tick: every thing in a tick gets the same dt, and the first one comes round again.
        static float last_dt = -1.0f;
        static int first_id = -1;
        bool new_tick = false;
        if (dt != last_dt) new_tick = true, last_dt = dt, first_id = T_ID(thing);
        else if (T_ID(thing) == first_id) new_tick = true;
        if (new_tick) {
            cleanup_stale_tethers();
            update_all_tethers(dt, true, 0);
        }
        bool elastic = false, chain = false;
        struct TetherData *d = tether_data(T_ID(thing));
        for (int k = 0; d && k < d->nlinks; k++)
            if (d->links[k].elasticity > 0.0f) elastic = true;
            else chain = true;
        if (elastic) update_all_tethers(dt, false, T_ID(thing));
        if (chain) update_all_tethers(dt, true, 0);  // at low frame rates, avoids a one-frame overshoot
    }
    pthread_mutex_unlock(&gTetherLock);
    return result;
}

static bool my_apply_shift(uint8_t *unit, Vec2 destination, Vec2 shift, bool check_anim) {
    bool result = gOrigApplyShift(unit, destination, shift, check_anim);
    pthread_mutex_lock(&gTetherLock);
    struct TetherData *d = gTetherCount ? tether_data(T_ID(unit)) : NULL;
    for (int k = 0; d && k < d->nlinks; k++) {
        if (d->links[k].elasticity <= 0.0f) continue;
        uint8_t *target = tether_thing(d->links[k].target);
        if (!target) continue;
        float dx = T_LOC(unit).x - T_LOC(target).x, dy = T_LOC(unit).y - T_LOC(target).y;
        float dist_sq = dx * dx + dy * dy, limit = d->links[k].distance;
        if (dist_sq > limit * limit) {
            float dist = sqrtf(dist_sq);
            T_LOC(unit).x = T_LOC(target).x + dx / dist * limit;
            T_LOC(unit).y = T_LOC(target).y + dy / dist * limit;
        }
    }
    pthread_mutex_unlock(&gTetherLock);
    return result;
}

static void my_world_reset(void *world, bool reset_time) {
    pthread_mutex_lock(&gTetherLock);
    gTetherCount = 0;
    pthread_mutex_unlock(&gTetherLock);
    gOrigWorldReset(world, reset_time);
}

// ---- Lua side: EnginepatchTethers ----

typedef int (*LuaCFn)(void *L);
static double lua_number_arg(void *L, int i, double dflt) {
    if (((int (*)(void *, int))G(kLuaType))(L, i) <= 0) return dflt;  // none or nil
    return ((double (*)(void *, int, int *))G(kLuaToNumberX))(L, i, NULL);
}
static int lua_int_arg(void *L, int i) {
    return (int)((long (*)(void *, int, int *))G(kLuaToIntegerX))(L, i, NULL);
}
static int lua_return_bool(void *L, bool b) {
    ((void (*)(void *, int))G(kLuaPushBoolean))(L, b);
    return 1;
}

static int lua_tethers_add(void *L) {
    int source_id = lua_int_arg(L, 1), target_id = lua_int_arg(L, 2);
    float distance = (float)lua_number_arg(L, 3, 0.0), retract = (float)lua_number_arg(L, 4, 0.0),
          elasticity = (float)lua_number_arg(L, 5, 0.0), track_z = (float)lua_number_arg(L, 6, 0.0);
    uint8_t *source = tether_thing(source_id), *target = tether_thing(target_id);
    const char *refused = !source || !target                       ? "no such thing"
                          : T_ID(source) != source_id || T_ID(target) != target_id ? "thing id mismatch"
                          : elasticity > 0.0f && !T_PHYS(source) ? "elastic source has no physics"
                                                                   : NULL;
    if (refused) {
        logf_("tethers.add(%d, %d): %s", source_id, target_id, refused);
        return lua_return_bool(L, false);
    }
    pthread_mutex_lock(&gTetherLock);
    struct TetherData *src = tether_data_add(source_id);
    struct TetherLink *link = NULL;
    for (int k = 0; src && k < src->nlinks; k++)
        if (src->links[k].target == target_id) link = &src->links[k];
    if (src && !link && src->nlinks < kMaxLinks) link = &src->links[src->nlinks++];
    struct TetherData *tgt = link ? tether_data_add(target_id) : NULL;
    if (link && tgt) {
        *link = (struct TetherLink){target_id, distance, elasticity, retract, track_z};
        bool listed = false;
        for (int k = 0; k < tgt->nfrom; k++) listed |= tgt->from[k] == source_id;
        if (!listed && tgt->nfrom < kMaxFrom) tgt->from[tgt->nfrom++] = source_id;
    }
    pthread_mutex_unlock(&gTetherLock);
    if (!link || !tgt) {
        logf_("tethers.add(%d, %d): table full", source_id, target_id);
        return lua_return_bool(L, false);
    }
    if (elasticity > 0.0f) ((AddComponentFn)G(kThingAddComponent))(source, T_PHYS(source));
    if (gTetherLogged < 10) {
        gTetherLogged++;
        logf_("tethers.add(%d, %d, distance %.0f, retract %.0f, elasticity %.0f, track z %.2f)", source_id, target_id,
              distance, retract, elasticity, track_z);
    }
    return lua_return_bool(L, true);
}

static int lua_tethers_remove(void *L) {
    int source_id = lua_int_arg(L, 1), target_id = lua_int_arg(L, 2);
    pthread_mutex_lock(&gTetherLock);
    struct TetherData *src = tether_data(source_id), *tgt = tether_data(target_id);
    if (src) drop_link(src, target_id);
    if (tgt) drop_from(tgt, source_id);
    pthread_mutex_unlock(&gTetherLock);
    return lua_return_bool(L, true);
}

static int lua_tethers_remove_all(void *L) {
    int id = lua_int_arg(L, 1);
    pthread_mutex_lock(&gTetherLock);
    remove_all_for(id);
    pthread_mutex_unlock(&gTetherLock);
    return 0;
}

static int lua_tethers_clear_all(void *L) {
    (void)L;
    pthread_mutex_lock(&gTetherLock);
    gTetherCount = 0;
    pthread_mutex_unlock(&gTetherLock);
    return 0;
}

static void my_open_libs(void *L) {
    gOrigOpenLibs(L);
    static const struct {
        const char *name;
        LuaCFn fn;
    } fns[] = {{"add", lua_tethers_add},
               {"remove", lua_tethers_remove},
               {"remove_all", lua_tethers_remove_all},
               {"clear_all", lua_tethers_clear_all}};
    ((void (*)(void *, int, int))G(kLuaCreateTable))(L, 0, 4);
    for (size_t i = 0; i < sizeof fns / sizeof fns[0]; i++) {
        ((void (*)(void *, LuaCFn, int))G(kLuaPushCClosure))(L, fns[i].fn, 0);
        ((void (*)(void *, int, const char *))G(kLuaSetField))(L, -2, fns[i].name);
    }
    ((void (*)(void *, const char *))G(kLuaSetGlobal))(L, "EnginepatchTethers");
}

static void install_tethers(void) {
    if (getenv("ENGINEPATCH_NO_TETHERS")) {
        logf_("tethers: disabled (ENGINEPATCH_NO_TETHERS)");
        return;
    }
    if (memcmp((const void *)G(kPhysicsOfInterest), kOfInterestCode, sizeof kOfInterestCode) != 0 ||
        memcmp((const void *)G(kPhysicsUpdateThing), kUpdateThingStart, sizeof kUpdateThingStart) != 0 ||
        memcmp((const void *)G(kUnitApplyShift), kApplyShiftStart, sizeof kApplyShiftStart) != 0 ||
        memcmp((const void *)G(kWorldReset), kWorldResetStart, sizeof kWorldResetStart) != 0 ||
        memcmp((const void *)G(kLuaLOpenLibs), kOpenLibsStart, sizeof kOpenLibsStart) != 0) {
        logf_("tethers: NOT installed (unexpected code)");
        return;
    }
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&gTetherLock, &attr);
    gOrigUpdateThing = (UpdateThingFn)make_trampoline((uintptr_t)G(kPhysicsUpdateThing));
    gOrigApplyShift = (ApplyShiftFn)make_trampoline((uintptr_t)G(kUnitApplyShift));
    gOrigWorldReset = (WorldResetFn)make_trampoline((uintptr_t)G(kWorldReset));
    gOrigOpenLibs = (OpenLibsFn)make_trampoline((uintptr_t)G(kLuaLOpenLibs));
    if (!gOrigUpdateThing || !gOrigApplyShift || !gOrigWorldReset || !gOrigOpenLibs) return;
    bool ok = redirect((uintptr_t)G(kPhysicsOfInterest), (void *)my_of_interest) &&
              redirect((uintptr_t)G(kPhysicsUpdateThing), (void *)my_update_thing) &&
              redirect((uintptr_t)G(kUnitApplyShift), (void *)my_apply_shift) &&
              redirect((uintptr_t)G(kWorldReset), (void *)my_world_reset) &&
              redirect((uintptr_t)G(kLuaLOpenLibs), (void *)my_open_libs);
    logf_("tethers: %s", ok ? "installed" : "FAILED");
}

// ---- text buffers (sStringsBuffer, sTempStringsBuffer) ----

// Every text string the game loads (Game/Text/<lang>/*.sjson) is copied into sgg::sStringsBuffer, 7 MB in .bss. English
// with the mod uses 3.7 MB; the engine warns past half. Other languages are longer, so Hell2Modding moves this buffer
// and the 256 KB temporary one (used while a second language loads) to 8x larger allocations. On Mac only two
// functions touch the buffers themselves: CopyToStringsBuffer and CleanupAndCopyVerbatimString (both static, called
// from text loading). GameDataManager::ReadTextData only resets the two lengths and the "use temp" flag. So both
// functions are replaced here with the same logic on larger buffers; the length and flag variables stay the engine's.
// CleanupAndCopyVerbatimString drops tabs and CRs, writes each newline as " \n " (4 bytes), and trims leading and
// trailing whitespace and "\n" escapes. The original checks the temp buffer against the main buffer's size; here each
// buffer has its own. The fill level is in the periodic "items … text … temp" log line (as a share of the original 7 MB).
enum : uintptr_t {
    kCopyToStringsBuffer = 0x1001a1ff0,          // sgg::CopyToStringsBuffer(char const*, unsigned long)
    kCleanupAndCopyVerbatim = 0x1001a2b40,       // sgg::CleanupAndCopyVerbatimString(char const*, unsigned long)
    kStringsUseTemp = 0x103d0bd58,               // bool: copy into the temporary buffer
};
static const uint32_t kCopyToStringsStart[4] = {0xd10183ff, 0xa9025ff8, 0xa90357f6, 0xa9044ff4};
static const uint32_t kCleanupCopyStart[4] = {0xd10103ff, 0xa90157f6, 0xa9024ff4, 0xa9037bfd};
enum : size_t { kStringsSize = 7340032 * 8, kTempStringsSize = 262144 * 8 };
static char *gStrings, *gTempStrings;

struct TextTarget {
    char *buf;
    size_t *len, cap;
    const char *name;
};

static struct TextTarget text_target(void) {
    if (*(const uint8_t *)G(kStringsUseTemp))
        return (struct TextTarget){gTempStrings, (size_t *)G(kTempStringsBufferLen), kTempStringsSize, "temporary"};
    return (struct TextTarget){gStrings, (size_t *)G(kStringsBufferLen), kStringsSize, "main"};
}

static char *my_copy_to_strings_buffer(const char *src, size_t n) {
    struct TextTarget t = text_target();
    if (*t.len + n + 1 > t.cap) {
        logf_("text buffer: %s buffer out of space (%zu + %zu > %zu)", t.name, *t.len, n + 1, t.cap);
        return NULL;
    }
    char *dst = t.buf + *t.len;
    memcpy(dst, src, n);
    dst[n] = 0;
    *t.len += n + 1;
    return dst;
}

static bool text_space(unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static char *my_cleanup_and_copy_verbatim(const char *src, size_t n) {
    struct TextTarget t = text_target();
    size_t start_len = *t.len;
    if (start_len + n > t.cap) {
        logf_("text buffer: %s buffer out of space (%zu + %zu > %zu)", t.name, start_len, n, t.cap);
        return NULL;
    }
    char *dst = t.buf + start_len;
    int end = 0;
    for (size_t k = 0; k < n; k++) {
        unsigned char c = (unsigned char)src[k];
        if (c == '\t' || c == '\r') continue;
        if (c == '\n') {
            if (start_len + (size_t)end + 4 > t.cap) {
                logf_("text buffer: %s buffer out of space", t.name);
                return NULL;
            }
            memcpy(dst + end, " \\n ", 4);
            end += 4;
            continue;
        }
        dst[end++] = (char)c;
    }
    int begin = 0;
    if (end >= 2) {
        int last = end - 1, i = 0;
        while (i < last) {
            if (text_space(dst[i])) begin++, i++;
            else if (dst[i] == '\\' && dst[i + 1] == 'n') begin += 2, i += 2;
            else break;
        }
        for (int j = last; j > begin;) {
            if (text_space(dst[j])) end--, j--;
            else if (dst[j] == 'n' && dst[j - 1] == '\\') end -= 2, j -= 2;
            else break;
        }
    }
    dst[end] = 0;
    size_t kept = (size_t)(end - begin + 1);
    memmove(dst, dst + begin, kept);
    *t.len = start_len + kept;
    return dst;
}

// Runs the engine's functions and ours on the same inputs (before redirecting, while the buffers are still empty), so
// a difference in the port shows at launch instead of as subtly wrong text.
typedef char *(*TextCopyFn)(const char *, size_t);
static bool text_buffers_agree(void) {
    // "\n" is a real newline, "\\n" a backslash-n escape as written in the text files.
    static const char *const samples[] = {
        "", "a", " ", "\n", "Hello", "  padded  ", "\tTabbed\r\nline\n", "line one\nline two",
        "\\nescaped start", "escaped end\\n", " \\n mixed \\n ", "\n\n\n", "trail\n  \t",
        "{#Emph}Formatted{#Prev} text with \\n escapes and\nnewlines.  ",
    };
    size_t *len = (size_t *)G(kStringsBufferLen);
    if (*len != 0 || *(const uint8_t *)G(kStringsUseTemp)) return false;
    char *engine_buf = (char *)G(0x103d4bd68);  // sgg::sStringsBuffer
    bool same = true;
    for (int fn = 0; fn < 2; fn++)
        for (size_t i = 0; i < sizeof samples / sizeof samples[0]; i++) {
            const char *sample = samples[i];
            size_t n = strlen(sample);
            TextCopyFn engine = (TextCopyFn)G(fn ? kCleanupAndCopyVerbatim : kCopyToStringsBuffer);
            TextCopyFn ours = fn ? my_cleanup_and_copy_verbatim : my_copy_to_strings_buffer;
            *len = 0;
            char *a = engine(sample, n);
            size_t a_len = *len;
            *len = 0;
            char *b = ours(sample, n);
            size_t b_len = *len;
            if (a_len != b_len || memcmp(a, b, a_len) != 0 || a != engine_buf || b != gStrings) {
                logf_("text buffers: %s differs on sample %zu (%zu vs %zu bytes)",
                      fn ? "CleanupAndCopyVerbatimString" : "CopyToStringsBuffer", i, a_len, b_len);
                same = false;
            }
        }
    *len = 0;
    memset(engine_buf, 0, 4096);
    memset(gStrings, 0, 4096);
    return same;
}

static void install_text_buffers(void) {
    if (getenv("ENGINEPATCH_NO_TEXT_BUFFERS")) {
        logf_("text buffers: disabled (ENGINEPATCH_NO_TEXT_BUFFERS)");
        return;
    }
    if (memcmp((const void *)G(kCopyToStringsBuffer), kCopyToStringsStart, sizeof kCopyToStringsStart) != 0 ||
        memcmp((const void *)G(kCleanupAndCopyVerbatim), kCleanupCopyStart, sizeof kCleanupCopyStart) != 0) {
        logf_("text buffers: NOT installed (unexpected code)");
        return;
    }
    // Reserved, not committed: only the pages text is written to cost memory.
    gStrings = mmap(NULL, kStringsSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    gTempStrings = mmap(NULL, kTempStringsSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (gStrings == MAP_FAILED || gTempStrings == MAP_FAILED) return;
    if (!text_buffers_agree()) {
        logf_("text buffers: NOT installed (the port differs from the engine)");
        return;
    }
    bool ok = redirect((uintptr_t)G(kCopyToStringsBuffer), (void *)my_copy_to_strings_buffer) &&
              redirect((uintptr_t)G(kCleanupAndCopyVerbatim), (void *)my_cleanup_and_copy_verbatim);
    logf_("text buffers 7 MB -> %zu MB, 256 KB -> %zu MB: %s", (size_t)kStringsSize >> 20,
          (size_t)kTempStringsSize >> 20, ok ? "installed" : "FAILED");
}

// ---- package overrides ----

typedef void (*LoadPackageFn)(void *self, uint32_t name, uint32_t group);
typedef uint32_t (*StringInternFn)(const char *s, unsigned long length);
enum { kMaxOverrides = 64, kMaxListed = 16 };
struct PackageOverride {
    char *names[kMaxListed + 1];  // the package, then the packages to load in its place
    int count;                    // entries in names[1..]
    uint32_t ids[kMaxListed + 1];
};
static struct PackageOverride gOverrides[kMaxOverrides];
static int gOverrideCount;
static LoadPackageFn gOrigLoadPackage;
static pthread_once_t gOverrideIdsOnce = PTHREAD_ONCE_INIT;
static char gImagePath[1024];

// Interned on first use: by then the string table exists (and, in replace mode, is ours).
static void intern_override_ids(void) {
    StringInternFn intern = (StringInternFn)G(kStringIntern);
    for (int i = 0; i < gOverrideCount; i++)
        for (int j = 0; j <= gOverrides[i].count; j++)
            gOverrides[i].ids[j] = intern(gOverrides[i].names[j], strlen(gOverrides[i].names[j]));
}

static void my_load_package(void *self, uint32_t name, uint32_t group) {
    pthread_once(&gOverrideIdsOnce, intern_override_ids);
    for (int i = 0; i < gOverrideCount; i++) {
        if (gOverrides[i].ids[0] != name) continue;
        logf_("LoadPackage %s: loading %d packages in its place", gOverrides[i].names[0], gOverrides[i].count);
        for (int j = 1; j <= gOverrides[i].count; j++) gOrigLoadPackage(self, gOverrides[i].ids[j], group);
        return;
    }
    gOrigLoadPackage(self, name, group);
}

// <app>/Contents/MacOS/<exe> -> <app>/Contents/Resources/Content/Scripts/Modloader/package_overrides.tsv
static int read_package_overrides(void) {
    char path[1200];
    char *macos = strstr(gImagePath, "/Contents/MacOS/");
    if (!macos) return 0;
    snprintf(path, sizeof path, "%.*s/Contents/Resources/Content/Scripts/Modloader/package_overrides.tsv",
             (int)(macos - gImagePath), gImagePath);
    FILE *f = fopen(path, "r");
    if (!f) {
        logf_("package overrides: no %s (mod not installed?); LoadPackage not hooked", path);
        return 0;
    }
    char line[4096];
    while (fgets(line, sizeof line, f) && gOverrideCount < kMaxOverrides) {
        line[strcspn(line, "\r\n")] = 0;
        struct PackageOverride *o = &gOverrides[gOverrideCount];
        int n = 0;
        for (char *field = strtok(line, "\t"); field && n <= kMaxListed; field = strtok(NULL, "\t"))
            o->names[n++] = strdup(field);
        if (n < 2) continue;
        o->count = n - 1;
        gOverrideCount++;
    }
    fclose(f);
    logf_("package overrides: %d lists from %s", gOverrideCount, path);
    return gOverrideCount > 0;
}

static void install_package_overrides(void) {
    if (!read_package_overrides()) return;
    gOrigLoadPackage = (LoadPackageFn)make_trampoline((uintptr_t)G(kLoadPackage));
    if (!gOrigLoadPackage || !redirect((uintptr_t)G(kLoadPackage), (void *)my_load_package)) {
        logf_("package overrides: hooking LoadPackage FAILED");
        return;
    }
    logf_("package overrides: LoadPackage hooked");
}

static void install_audio_diagnostics(void) {
    gOrigLoadVoiceBank = (LoadVoiceBankFn)make_trampoline((uintptr_t)G(kLoadVoiceBank));
    gOrigLoadBank = (LoadBankFn)make_trampoline((uintptr_t)G(kLoadBank));
    if (!gOrigLoadVoiceBank || !gOrigLoadBank) return;
    if (redirect((uintptr_t)G(kLoadVoiceBank), (void *)my_load_voice_bank) &&
        redirect((uintptr_t)G(kLoadBank), (void *)my_load_bank))
        logf_("audio: logging LoadVoiceBank and LoadBank");
}

static int install_replacement(void) {
    if (*(uint8_t *)G(kInitialized)) {
        logf_("replace: the engine already initialized its intern table; not replacing");
        return 0;
    }
    gHash = (HashFn)G(kHash);
    gHashes = mmap(NULL, sizeof(uint64_t) * kSlots, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    gIndices = mmap(NULL, sizeof(uint32_t) * kSlots, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    gBuffer = mmap(NULL, kBufferBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (gHashes == MAP_FAILED || gIndices == MAP_FAILED || gBuffer == MAP_FAILED) {
        logf_("replace: mmap failed");
        return 0;
    }
    memset(gIndices, 0xff, sizeof(uint32_t) * kSlots);

    if (!redirect((uintptr_t)G(kStringIntern), (void *)my_string_intern)) return 0;
    if (!redirect((uintptr_t)G(kLookup), (void *)my_lookup)) return 0;

    // Do what the App constructor's inlined init would, against our tables, and mark it done so it skips.
    *(char **)G(kGStringBuffer) = gBuffer;
    *(uint8_t *)G(kInitialized) = 1;
    uint32_t seed = my_string_intern((const char *)G(kSeedString), 0);
    logf_("replace: installed (%u slots, %u MB); seed string \"%s\" -> %u", kSlots, kBufferBytes >> 20,
          (const char *)G(kSeedString), seed);
    return 1;
}

// ---- observer ----

static void *observe(void *arg) {
    (void)arg;
    uint32_t last_items = UINT32_MAX;
    int last_pool = -1, last_audio = -1, last_voice = -1;
    int last_actors = -1, actors_stable = 0;
    int audio = getenv("ENGINEPATCH_AUDIO") != NULL;
    unsigned quiet = 0;
    for (;;) {
        int pool = *(volatile int32_t *)G(kLuaMemoryPoolSize);
        if (pool != last_pool) {
            logf_("LuaMemoryPoolSize = %d MB%s", pool, pool < 1 ? " (no fixed pool)" : "");
            last_pool = pool;
        }
        if (audio) {
            int actors = actor_count();
            if (actors != last_actors) {
                last_actors = actors;
                actors_stable = 0;
            } else if (actors > 0 && ++actors_stable == 10) {
                dump_actors();
            }
        }
        int audio_pool = *(volatile int32_t *)G(kAudioMemoryPoolSize);
        int voice_pool = *(volatile int32_t *)G(kAudioMemoryPoolVoiceSize);
        if (audio_pool != last_audio || voice_pool != last_voice) {
            logf_("AudioMemoryPoolSize = %d MB, AudioMemoryPoolVoiceSize = %d MB%s", audio_pool, voice_pool,
                  audio_pool == 0 ? " (no fixed FMOD pool)" : "");
            last_audio = audio_pool;
            last_voice = voice_pool;
        }
        uint32_t items = *(volatile uint32_t *)G(kItemCount);
        uint32_t bytes = *(volatile uint32_t *)G(kBufferLen);
        uint64_t sbytes = *(volatile uint64_t *)G(kStringsBufferLen);
        uint64_t tbytes = *(volatile uint64_t *)G(kTempStringsBufferLen);
        if (items != last_items || ++quiet >= 50) {
            logf_("items %7u (%5.1f%% of %u slots)  bytes %8u (%5.1f%% of 12 MB)  text %7llu (%5.1f%% of 7 MB)  "
                  "temp %6llu (%5.1f%%)",
                  items, 100.0 * items / kOrigSlots, kOrigSlots, bytes, 100.0 * bytes / kOrigBufferBytes,
                  (unsigned long long)sbytes, 100.0 * sbytes / kStringsBufferBytes, (unsigned long long)tbytes,
                  100.0 * tbytes / kTempStringsBufferBytes);
            last_items = items;
            quiet = 0;
        }
        usleep(200 * 1000);
    }
    return NULL;
}

static int find_game_image(void) {
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        const struct mach_header_64 *mh = (const struct mach_header_64 *)_dyld_get_image_header(i);
        if (mh->filetype != MH_EXECUTE) continue;
        const struct load_command *lc = (const struct load_command *)(mh + 1);
        for (uint32_t c = 0; c < mh->ncmds; c++, lc = (const void *)((const char *)lc + lc->cmdsize)) {
            if (lc->cmd != LC_UUID) continue;
            if (memcmp(((const struct uuid_command *)lc)->uuid, kExpectedUUID, 16) != 0) {
                logf_("game binary UUID doesn't match this enginepatch build; doing nothing");
                return 0;
            }
            gSlide = _dyld_get_image_vmaddr_slide(i);
            snprintf(gImagePath, sizeof gImagePath, "%s", _dyld_get_image_name(i));
            logf_("game image %s, slide %#lx", gImagePath, (unsigned long)gSlide);
            return 1;
        }
    }
    logf_("game image not found");
    return 0;
}

// FMOD::Studio::System::getEvent(const char *path, EventDescription **) const; `this` comes first.
extern int fmod_get_event(const void *system, const char *path, void **description) __asm__(
    "__ZNK4FMOD6Studio6System8getEventEPKcPPNS0_16EventDescriptionE");

static int get_event_bare_guid(const void *system, const char *path, void **description) {
    const char *name = path;
    if (strncmp(path, "event:{", 7) == 0) name = path + 6;
    int result = fmod_get_event(system, name, description);
    if (result != 0)
        logf_("getEvent %s: FMOD error %d", path, result);
    else if (name != path && getenv("ENGINEPATCH_AUDIO"))
        logf_("getEvent %s -> %s", path, name);
    return result;
}

__attribute__((used, section("__DATA,__interpose"))) static const struct {
    const void *replacement, *original;
} kInterposeGetEvent = {(const void *)get_event_bare_guid, (const void *)fmod_get_event};

__attribute__((constructor)) static void init(void) {
    const char *path = getenv("ENGINEPATCH_LOG");
    if (!path) return;
    clock_gettime(CLOCK_MONOTONIC, &gStart);
    gLog = fopen(path, "a");
    const char *mode = getenv("ENGINEPATCH_INTERN_MODE");
    if (!mode) mode = "observe";
    logf_("enginepatch loaded, pid %d, mode %s", getpid(), mode);
    // Don't pass enginepatch on to child processes.
    unsetenv("DYLD_INSERT_LIBRARIES");
    if (!find_game_image()) return;
    logf_("at load: sInitialized %u, items %u, bytes %u", *(uint8_t *)G(kInitialized), *(uint32_t *)G(kItemCount),
          *(uint32_t *)G(kBufferLen));
    install_sort_score_fix();
    install_frame_allocator_size();
    install_is_obscuring_guard();
    install_package_overrides();
    install_bink_rendering();
    install_sprite_outlines();
    install_tethers();
    install_text_buffers();
    if (strcmp(mode, "replace") == 0) gReplaced = install_replacement();
    if (getenv("ENGINEPATCH_AUDIO")) install_audio_diagnostics();
    pthread_t t;
    pthread_create(&t, NULL, observe, NULL);
    pthread_detach(t);
}
