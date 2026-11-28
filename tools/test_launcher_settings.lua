-- Desktop check for Modloader's launcher settings (modloader/modloader.lua, "Launcher settings"): the config overlay and the
-- start-region redirect of StartNewRun. Loads modloader.lua alone (no plugins) from a scratch folder.
--
-- Usage: ~/.local/lua52/bin/lua tools/test_launcher_settings.lua SCRATCH_DIR

local dir = assert( arg[1], "usage: test_launcher_settings.lua SCRATCH_DIR" )
local failures = 0
local function check( what, ok )
	print( ( ok and "ok   " or "FAIL " ) .. what )
	if not ok then failures = failures + 1 end
end
local function write( path, text )
	local f = assert( io.open( path, "w" ) )
	f:write( text )
	f:close()
end

local root = dir .. "/Scripts/Modloader"
os.execute( "mkdir -p '" .. root .. "'" )
write( root .. "/config_values.lua", [[return { ["Mod.cfg"] = { ["config|a"] = false, ["config|b"] = 1 } }]] )
local settings = dir .. "/settings.lua"
write( settings, [[return { startRegion = "Elysium", config = { ["Mod.cfg"] = { ["config|a"] = true } } }]] )

ModloaderEmit = function( msg ) print( "modloader | " .. msg ) end
function LoadPackages() end
ModloaderRoot = root
ModloaderSettings = settings
local modloaderPath = arg[0]:gsub( "tools/test_launcher_settings%.lua$", "modloader/modloader.lua" )
assert( loadfile( modloaderPath ) )()
local S = Modloader

check( "config overlay replaces a saved value", S.configValues["Mod.cfg"]["config|a"] == true )
check( "config overlay keeps other values", S.configValues["Mod.cfg"]["config|b"] == 1 )

local seen
local doorOverrides = { Keep = 1 }
local function vanillaStartNewRun( prevRun, args ) seen = args; return {} end
StartNewRun = vanillaStartNewRun
S.wrapStartNewRun()
S.wrapStartNewRun()
check( "wrapped once", StartNewRun == S.startNewRunWrapper )

StartNewRun( nil, { StartingBiome = "Tartarus", RunOverrides = doorOverrides } )
check( "Tartarus door goes to Elysium", seen.StartingBiome == "Elysium" )
check( "earlier regions reached", seen.RunOverrides.EnteredBiomes == 2 and seen.RunOverrides.BiomesReached.Tartarus
	and seen.RunOverrides.BiomesReached.Asphodel and not seen.RunOverrides.BiomesReached.Elysium )
check( "door's RunOverrides kept, not mutated", seen.RunOverrides.Keep == 1 and doorOverrides.EnteredBiomes == nil )

StartNewRun( nil, { StartingBiome = "F" } )
check( "vanilla run untouched", seen.StartingBiome == "F" and seen.RunOverrides == nil )
StartNewRun( nil, { StartingBiome = "Tartarus", ActiveBounty = "X" } )
check( "bounty untouched", seen.StartingBiome == "Tartarus" )
StartNewRun( nil, { StartingBiome = "Tartarus", RoomName = "RoomOpening" } )
check( "fresh-file run untouched", seen.StartingBiome == "Tartarus" )

write( settings, [[return { startRegion = "Tartarus" }]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "setting re-read each run", seen.StartingBiome == "Tartarus" and seen.RunOverrides == nil )

write( settings, [[return { startRegion = ]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "broken settings file ignored", seen.StartingBiome == "Tartarus" )
os.remove( settings )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "missing settings file ignored", seen.StartingBiome == "Tartarus" )

StartNewRun = vanillaStartNewRun
S.wrapStartNewRun()
check( "wrapped again after RunLogic.lua reruns", StartNewRun == S.startNewRunWrapper )

print( failures == 0 and "all passed" or ( failures .. " failed" ) )
os.exit( failures == 0 and 0 or 1 )
