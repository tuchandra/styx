#include "common.h"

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

void install_sprite_outlines(void) {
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
