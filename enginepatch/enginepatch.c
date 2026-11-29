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
//   ENGINEPATCH_NO_BINK=1    don't install the Bink flash/outline fix (below).
//   ENGINEPATCH_BINK_TEST=flash:RRGGBBAA or outline:RRGGBBAA   draw every plain Bink draw as a flash or an outline,
//                    to check the fix on the main menu (its background is a Bink movie).
//
// Always on: flashes and outlines on Bink-animated drawables (see that section below).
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
    install_is_obscuring_guard();
    install_package_overrides();
    install_bink_rendering();
    if (strcmp(mode, "replace") == 0) gReplaced = install_replacement();
    if (getenv("ENGINEPATCH_AUDIO")) install_audio_diagnostics();
    pthread_t t;
    pthread_create(&t, NULL, observe, NULL);
    pthread_detach(t);
}
