# GodsAPI: keepsake text order (upstream report)

Draft issue for https://github.com/excellent-ae/zannc-GodsAPI. Not posted yet. Background is in `history.md`, "Keepsake names"; our build's workaround is in [Pitfalls](pitfalls.md) ("Text entries need their `InheritFrom` parent listed earlier").

## Issue

**Title:** CreateKeepsake: `_Tray` text can be written before its parent, so the equipped keepsake shows no name

`CreateKeepsake` (plugins/main.lua, 2.1.5) builds `textsins` as a table keyed by Id and turns it into objects with `for id, config in pairs(textsins)`. Lua's `pairs()` order isn't defined, and the game's Lua 5.2 randomises string hashing per process, so the order changes from launch to launch.

`<keepsake>_Tray` (and `_Expired`) have `InheritFrom = <keepsake>`. When `_Tray` lands before its parent in `TraitText.<lang>.sjson`, it doesn't inherit `DisplayName`. In the keepsake rack during a run, an equipped keepsake then shows its description but a blank name. Vanilla text files always list the parent first.

Seen with SharedKeepsakePort 1.5.0 (e.g. Evergreen Acorn); which keepsakes are affected varies by launch.

Suggested fix: write the text objects in a fixed order with the base entry first. Sorting the Ids is enough, because each inheriting Id extends its parent's Id (`X_Tray`, `X_Expired` → `X`) and a prefix sorts first:

```diff
--- a/plugins/main.lua
+++ b/plugins/main.lua
@@ -1184,8 +1184,15 @@
     local textObjects = {}
-    for id, config in pairs(textsins) do
+    -- pairs() order is random per launch; "<keepsake>_Tray" and "_Expired" inherit from
+    -- "<keepsake>", and the game only resolves InheritFrom against entries listed earlier.
+    -- Sorting puts each parent first (a prefix sorts before its extensions).
+    local ids = {}
+    for id in pairs(textsins) do table.insert(ids, id) end
+    table.sort(ids)
+    for _, id in ipairs(ids) do
+        local config = textsins[id]
         local object = sjson.to_object({
             Id = id,
             InheritFrom = config.InheritFrom,
             DisplayName = config.DisplayName,
             Description = config.Description,
         }, Order)
         table.insert(textObjects, object)
     end
```

The `vfxins` loop just below uses the same `pairs()` pattern, but its entries don't inherit from each other, so its order doesn't matter.

## Notes (not for the issue)

- Evidence: in our installed `TraitText.en.sjson`, 5 of the 8 ported keepsakes had `_Tray` before the base entry. Those were the only entries out of order among ~55,000 inheriting entries in all English text files. Six runs of Lua 5.2 over the same keys gave six different orders.
- The Windows claim is inferred from the code and Lua's per-process hashing; nobody has seen it on Windows.
- A sturdier fix would make `textsins` an ordered array of `{ id, config }`, so it would still work if a future entry's name doesn't extend its parent's. That touches every `textsins[...] = {...}` line.
- The `macrosText` and `screenTexts` loops (lines 693, 728) also use `pairs()`, but their only `InheritFrom` is vanilla's `BaseBoon`, which is already earlier in the file.
