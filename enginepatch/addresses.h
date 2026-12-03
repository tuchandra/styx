// Every address enginepatch uses in the game binary, for the one Hades II build it supports (kExpectedUUID; deps.sh
// pins the same build). They are link-time addresses from `nm` (the game ships with symbols); G() adds the slide.
// After a game update: check the new UUID, look each symbol up again, and recheck each file's expected-instruction
// arrays (k...Start), which every install_* function compares before patching.

#pragma once

#include <stdint.h>

static const uint8_t kExpectedUUID[16] = {0x35, 0xCD, 0x2E, 0x50, 0x2D, 0x78, 0x3A, 0x63,
                                          0x83, 0x5B, 0x3E, 0xB1, 0x22, 0x4C, 0x6D, 0x65};

// Shared: string table, text buffer lengths, audio, package loading, memory pools, crash fixes.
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
    kLoadVoiceBank = 0x1001096d8,  // sgg::AudioManager::LoadVoiceBank(char const*, PackageGroup)
    kLoadBank = 0x1001087f4,       // sgg::AudioManager::LoadBank(eastl::string_view, PackageGroup)
    kLoadPackage = 0x1001629f4,    // sgg::GameAssetManager::LoadPackage(sgg::HashGuid, sgg::PackageGroup)
    kIsObscuring = 0x10023d270,    // sgg::Obstacle::IsObscuring(sgg::Thing*)
    kActors = 0x10444c3a0,         // AudioData::Data + 0x90: eastl::vector<ActorData> (48 bytes, name first)
    kAudioMemoryPoolSize = 0x10601fc80,       // MB; 0 = FMOD without a fixed pool (what Hell2Modding sets)
    kAudioMemoryPoolVoiceSize = 0x10601fc84,  // MB, added to the above
    kLuaMemoryPoolSize = 0x1062ab670,         // MB; default 150; 0 = no fixed pool (what Hell2Modding sets)
    kSortScoreSubSp = 0x1002399d4,  // sgg::Obstacle::UpdateSortScore: sub sp, sp, #816
    kSortScoreAddSp = 0x100239a18,  //   and its only epilogue: add sp, sp, #816
};

// crash_fixes.c: the thread frame allocator's constructor
enum : uintptr_t {
    kBumpCtorCapacity = 0x1002723b8,  // mov w20, #0x2000; movk w20, #0x3, lsl #16  (stored at +0x18)
    kBumpCtorAlloc = 0x1002723e4,     // mov w2, #0x2000; movk w2, #0x3, lsl #16    (posix_memalign size)
};

// bink_rendering.c
enum : uintptr_t {
    kCalcCamera = 0x1000d4580,              // sgg::ForgeRenderer::CmdRecord_CalculateCamera()
    kCalcCameraPage = 0x1004e6000,          //   its first instruction: adrp x9, this page
    kDoDrawBinkCalcCameraRet = 0x1001f186c, // DoDraw's Bink case, just after its bl CmdRecord_CalculateCamera
    kSetResourceDataFloat = 0x1000d3540,    // sgg::ForgeRenderer::CmdRecord_SetResourceDataFloat(HashGuid, float)
    kSetResourceDataFloat2 = 0x1000d36c8,   //   ...Float2(HashGuid, float, float)
    kSetResourceDataFloat4 = 0x1000d3854,   //   ...Float4(HashGuid, float, float, float, float)
    kLerpColorGuid = 0x10444cb80,           // DoDraw's statics: lerpColorGuid,
    kOutlineThresholdGuid = 0x10444caf0,    //   uOutlineThreshold,
    kStepSizeGuid = 0x10444cad0,            //   uStepSize
    kRecordEffect = 0x1004e6bc0,            // command-record state; byte 0 is the EShaderEffectType
    kGetShaderEffectFromName = 0x1000cd028, // sgg::getShaderEffectFromName(HashGuid): shader file name -> effect slot
    kEffectNames = 0x10048c5f8,             // const char *[40], "ShaderEffectType::<Name>", read by DrawManager::Load
    kEditorOutlineName = 0x100449a76,       //   entry 0x10: "ShaderEffectType::EditorOutline"
};

// sprite_outlines.c (sgg::world and GetActiveThing are also used by tethers.c)
enum : uintptr_t {
    kAddOutline = 0x100282da4,               // sgg::ScriptAction::AddOutline(ScriptArgs&)
    kRemoveOutline = 0x1002830d4,            // sgg::ScriptAction::RemoveOutline(ScriptArgs&)
    kOutlineDraw = 0x100189c50,              // sgg::OutlineSystem::DrawOutline(IRenderComponent*)
    kScriptArgsGetColor = 0x100188d74,       // sgg::ScriptArgs::GetColor() const
    kScriptArgsFloat = 0x100188f90,          // sgg::ScriptArgs::Float(char const*, float) const
    kScriptArgsBool = 0x100188ed4,           // sgg::ScriptArgs::Bool(char const*, bool) const
    kLuaTableGetLong = 0x100351de0,          // LuaTable::GetByRef<long>(char const*, long&) const
    kLuaTableGetTable = 0x100351d04,         // LuaTable::GetByRef<LuaTable>(char const*, LuaTable&) const
    kLuaTableGetLongAt = 0x1003520cc,        // LuaTable::GetByRef<long>(int, long&): optimised to (L, ref, i, out)
    kLuaTableDtor = 0x10034f9f0,             // LuaTable::~LuaTable()
    kWorldPtr = 0x10511eaa8,                 // sgg::world
    kGetActiveThing = 0x100258b70,           // sgg::World::GetActiveThing(int)
    kThingHasModelAnimation = 0x1002bfc10,   // sgg::Thing::HasModelAnimation() const
    kWorldOnDisposed = 0x10025323c,          // sgg::World::OnDisposed(IRenderComponent*)
};

// tethers.c
enum : uintptr_t {
    kPhysicsOfInterest = 0x10021a36c,   // sgg::PhysicsSystem::OfInterest(Thing*)
    kPhysicsUpdateThing = 0x10021a3cc,  // sgg::PhysicsSystem::UpdateThing(Thing*, float)
    kUnitApplyShift = 0x100365c20,      // sgg::Unit::ApplyShift(Vector2, Vector2, bool)
    kWorldReset = 0x100251228,          // sgg::World::Reset(bool)
    kThingAddComponent = 0x1002c54d8,   // sgg::Thing::AddComponent(ThingComponent*)
    kThingSetLocation = 0x1002c0b00,    // sgg::Thing::SetLocation(Vector2)
    kLuaLOpenLibs = 0x10002cb50,
    kLuaCreateTable = 0x100014fe0,
    kLuaPushBoolean = 0x100014dc4,
    kLuaPushCClosure = 0x100014cfc,
    kLuaSetField = 0x100015214,
    kLuaSetGlobal = 0x100015148,
    kLuaToIntegerX = 0x1000147d0,
    kLuaToNumberX = 0x100014770,
    kLuaType = 0x100014538,
};

// text_buffers.c
enum : uintptr_t {
    kCopyToStringsBuffer = 0x1001a1ff0,          // sgg::CopyToStringsBuffer(char const*, unsigned long)
    kCleanupAndCopyVerbatim = 0x1001a2b40,       // sgg::CleanupAndCopyVerbatimString(char const*, unsigned long)
    kStringsUseTemp = 0x103d0bd58,               // bool: copy into the temporary buffer
};

// text_buffers.c: the engine's own 7 MB buffer, used only by the startup self-check
enum : uintptr_t { kStringsBuffer = 0x103d4bd68 };  // sgg::sStringsBuffer

// Engine sizes (for the observer's fill levels and the string table's size).
static const uint32_t kOrigSlots = 262144, kOrigBufferBytes = 12582912;
static const uint32_t kStringsBufferBytes = 7340032, kTempStringsBufferBytes = 262144;
