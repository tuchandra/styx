// Audio: the FMOD getEvent fix (always on) and the ENGINEPATCH_AUDIO diagnostics (see main.c).

#include "common.h"

// ---- audio diagnostics ----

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

int actor_count(void) {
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

void dump_actors(void) {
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

void install_audio_diagnostics(void) {
    gOrigLoadVoiceBank = (LoadVoiceBankFn)make_trampoline((uintptr_t)G(kLoadVoiceBank));
    gOrigLoadBank = (LoadBankFn)make_trampoline((uintptr_t)G(kLoadBank));
    if (!gOrigLoadVoiceBank || !gOrigLoadBank) return;
    if (redirect((uintptr_t)G(kLoadVoiceBank), (void *)my_load_voice_bank) &&
        redirect((uintptr_t)G(kLoadBank), (void *)my_load_bank))
        logf_("audio: logging LoadVoiceBank and LoadBank");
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
