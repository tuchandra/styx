#include "common.h"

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

void install_tethers(void) {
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
