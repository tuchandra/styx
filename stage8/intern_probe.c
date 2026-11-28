// Stage 8 probe: watch and optionally enlarge the engine's string-intern table, from a dylib loaded with
// DYLD_INSERT_LIBRARIES. The game's entitlements allow that (allow-dyld-environment-variables,
// disable-library-validation, allow-unsigned-executable-memory), so the install itself is untouched.
//
// Env:
//   MPS_LOG          log file path (required; nothing happens without it)
//   MPS_INTERN_MODE  "observe" (default): log the table's fill level.
//                    "replace": also redirect sgg::HashGuid::StringIntern and ::Lookup to tables 8x larger
//                    (2,097,152 slots, 64 MB of strings), like Hell2Modding's hook_sgg_HashGuid_StringIntern.
//
// Addresses are link-time addresses from `nm` for one build (UUID below); the dylib refuses any other build.
// The engine reads interned strings only through sgg::HashGuid::gStringBuffer, and only StringIntern, Lookup and
// the App constructor's inlined init touch the tables (README stage 8), so replacing the two functions and
// pointing gStringBuffer at our buffer is the whole change.

#include <fcntl.h>
#include <libkern/OSCacheControl.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <pthread.h>
#include <stdarg.h>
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
    kLuaMemoryPoolSize = 0x1062ab670,  // MB; default 150; 0 = no fixed pool (what Hell2Modding sets)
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
    int last_pool = -1;
    unsigned quiet = 0;
    for (;;) {
        int pool = *(volatile int32_t *)G(kLuaMemoryPoolSize);
        if (pool != last_pool) {
            logf_("LuaMemoryPoolSize = %d MB%s", pool, pool < 1 ? " (no fixed pool)" : "");
            last_pool = pool;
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
                logf_("game binary UUID doesn't match this probe's build; doing nothing");
                return 0;
            }
            gSlide = _dyld_get_image_vmaddr_slide(i);
            logf_("game image %s, slide %#lx", _dyld_get_image_name(i), (unsigned long)gSlide);
            return 1;
        }
    }
    logf_("game image not found");
    return 0;
}

__attribute__((constructor)) static void init(void) {
    const char *path = getenv("MPS_LOG");
    if (!path) return;
    clock_gettime(CLOCK_MONOTONIC, &gStart);
    gLog = fopen(path, "a");
    const char *mode = getenv("MPS_INTERN_MODE");
    if (!mode) mode = "observe";
    logf_("intern_probe loaded, pid %d, mode %s", getpid(), mode);
    // Don't pass the probe on to child processes.
    unsetenv("DYLD_INSERT_LIBRARIES");
    if (!find_game_image()) return;
    logf_("at load: sInitialized %u, items %u, bytes %u", *(uint8_t *)G(kInitialized), *(uint32_t *)G(kItemCount),
          *(uint32_t *)G(kBufferLen));
    if (strcmp(mode, "replace") == 0) gReplaced = install_replacement();
    pthread_t t;
    pthread_create(&t, NULL, observe, NULL);
    pthread_detach(t);
}
