// The mod's package override lists, applied in the engine's LoadPackage (see main.c).

#include "common.h"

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

void install_package_overrides(void) {
    if (!read_package_overrides()) return;
    gOrigLoadPackage = (LoadPackageFn)make_trampoline((uintptr_t)G(kLoadPackage));
    if (!gOrigLoadPackage || !redirect((uintptr_t)G(kLoadPackage), (void *)my_load_package)) {
        logf_("package overrides: hooking LoadPackage FAILED");
        return;
    }
    logf_("package overrides: LoadPackage hooked");
}
