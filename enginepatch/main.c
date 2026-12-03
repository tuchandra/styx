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

#include "common.h"

char gImagePath[1024];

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
    if (strcmp(mode, "replace") == 0) install_replacement();
    if (getenv("ENGINEPATCH_AUDIO")) install_audio_diagnostics();
    pthread_t t;
    pthread_create(&t, NULL, observe, NULL);
    pthread_detach(t);
}
