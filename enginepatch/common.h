// Shared by every enginepatch file: logging, the slide, and the code-patching helpers (common.c).

#pragma once

#include <fcntl.h>
#include <libkern/OSCacheControl.h>
#include <math.h>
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

#include "addresses.h"

extern uintptr_t gSlide;
#define G(addr) ((void *)((uintptr_t)(addr) + gSlide))

extern FILE *gLog;
extern struct timespec gStart;
extern char gImagePath[1024];  // the game executable's path (main.c)

void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Code patching (common.c).
int redirect(uintptr_t at, void *target);
int patch_instruction(uintptr_t at, uint32_t expected, uint32_t replacement);
int patch_pointer(uintptr_t at, const void *expected, const void *replacement);
void *make_trampoline(uintptr_t fn);

// sgg::World::GetActiveThing (sprite_outlines.c, tethers.c).
typedef uint8_t *(*GetActiveThingFn)(void *world, int id);

// Each fix's entry point, called once from init() in main.c.
void install_sort_score_fix(void);       // crash_fixes.c
void install_frame_allocator_size(void); // crash_fixes.c
void install_is_obscuring_guard(void);   // crash_fixes.c
void install_package_overrides(void);    // package_overrides.c
void install_bink_rendering(void);       // bink_rendering.c
void install_sprite_outlines(void);      // sprite_outlines.c
void install_tethers(void);              // tethers.c
void install_text_buffers(void);         // text_buffers.c
int install_replacement(void);           // string_intern.c
void install_audio_diagnostics(void);    // audio.c

// Audio actor list, for the observer's dump (audio.c).
int actor_count(void);
void dump_actors(void);
