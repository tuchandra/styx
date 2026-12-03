#include "common.h"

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
    char *engine_buf = (char *)G(kStringsBuffer);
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

void install_text_buffers(void) {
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
