#include "common.h"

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

void install_bink_rendering(void) {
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
