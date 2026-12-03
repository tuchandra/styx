// The string-intern table, 8x larger (ENGINEPATCH_INTERN_MODE=replace; see main.c).

#include "common.h"

static const uint32_t kSlots = kOrigSlots * 8;
static const uint32_t kBufferBytes = 64u << 20;

// ---- replacement tables ----

typedef uint64_t (*HashFn)(const char *, unsigned long);
static HashFn gHash;
static uint64_t *gHashes;
static uint32_t *gIndices;
static char *gBuffer;
static uint32_t gBufferLen, gItemCount;
static pthread_rwlock_t gLock = PTHREAD_RWLOCK_INITIALIZER;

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

int install_replacement(void) {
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
