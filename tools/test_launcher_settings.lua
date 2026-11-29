-- Desktop check for Modloader's launcher settings (modloader/modloader.lua, "Launcher settings"): the config overlay and the
-- start-region redirect of StartNewRun. Loads modloader.lua alone (no plugins) from a scratch folder.
--
-- Usage: ~/.local/lua52/bin/lua tools/test_launcher_settings.lua SCRATCH_DIR
-- Results go to io.stdout: the modloader replaces print.

local dir = assert( arg[1], "usage: test_launcher_settings.lua SCRATCH_DIR" )
local failures = 0
local function check( what, ok )
	io.stdout:write( ( ok and "ok   " or "FAIL " ) .. what .. "\n" )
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
-- Like the game's: the first room comes from ChooseStartingRoom's CreateRoom call.
local function vanillaStartNewRun( prevRun, args )
	seen = args
	seen.Room = CreateRoom ~= nil and CreateRoom( { Name = "Chosen" }, args ) or nil
	return {}
end
function CreateRoom( roomData ) return roomData end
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

local debugFile = dir .. "/debug.lua"
RoomData = { X_Boss01 = { Name = "X_Boss01", RoomSetName = "Asphodel" }, A_Boss01 = { Name = "A_Boss01", RoomSetName = "Tartarus" } }
write( debugFile, [[return { startRoom = "X_Boss01" }]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "debug startRoom: room and its region", seen.Room.Name == "X_Boss01" and seen.RoomName == nil and seen.StartingBiome == "Asphodel"
	and seen.RunOverrides.EnteredBiomes == 1 and seen.RunOverrides.BiomesReached.Tartarus )
write( debugFile, [[return { startRoom = "A_Boss01" }]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "debug startRoom in Tartarus", seen.Room.Name == "A_Boss01" and seen.StartingBiome == "Tartarus"
	and seen.RunOverrides.EnteredBiomes == 0 )
GameState = { ShrineUpgrades = { BiomeSpeedShrineUpgrade = 1 } }
function GetNumShrineUpgrades( name ) return GameState.ShrineUpgrades[name] or 0 end
MetaUpgradeData = { BiomeSpeedShrineUpgrade = { ChangeValue = 300 } }
local baseRun = vanillaStartNewRun
StartNewRun = function( prevRun, args ) CurrentRun = { BiomeTime = 0 }; return baseRun( prevRun, args ) end
S.wrapStartNewRun()
write( debugFile, [[return { startRoom = "X_Boss01" }]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "debug startRoom: region timer gets its time", CurrentRun.BiomeTime == 300 )
StartNewRun( nil, { StartingBiome = "F" } )
check( "region timer untouched without startRoom", CurrentRun.BiomeTime == 0 )
StartNewRun = vanillaStartNewRun
S.wrapStartNewRun()
GameState, GetNumShrineUpgrades, MetaUpgradeData, CurrentRun = nil, nil, nil, nil
write( debugFile, [[return { startRoom = "NoSuchRoom" }]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "CreateRoom restored after a startRoom run", CreateRoom( { Name = "Later" } ).Name == "Later" )
check( "debug startRoom unknown: ignored", seen.Room.Name == "Chosen" and seen.RunOverrides == nil )
write( debugFile, [[return { startRoom = "X_Boss01" }]] )
StartNewRun( nil, { StartingBiome = "Tartarus", ActiveBounty = "X" } )
check( "debug startRoom leaves bounties alone", seen.Room.Name == "Chosen" and seen.StartingBiome == "Tartarus" )
write( debugFile, [[return { heroHealth = 1000, heroMana = 1000 }]] )
CurrentRun = { Hero = { MaxHealth = 30, Health = 10, MaxMana = 50, Mana = 0 } }
function GetProcessedTraitData( args ) return { PropertyChanges = { { LuaProperty = args.TraitName:match( "MaxHealth" ) and "MaxHealth" or "MaxMana" } } } end
function AddTraitToHero( args )
	local change = args.TraitData.PropertyChanges[1]
	CurrentRun.Hero[change.LuaProperty] = CurrentRun.Hero[change.LuaProperty] + change.ChangeValue
end
StartNewRun( nil, { StartingBiome = "F" } )
local hero = CurrentRun.Hero
check( "debug heroHealth/heroMana: raised and filled", hero.MaxHealth == 1000 and hero.Health == 1000
	and hero.MaxMana == 1000 and hero.Mana == 1000 )
os.remove( debugFile )
RoomData, CurrentRun, GetProcessedTraitData, AddTraitToHero = nil, nil, nil, nil

write( settings, [[return { startRegion = ]] )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "broken settings file ignored", seen.StartingBiome == "Tartarus" )
os.remove( settings )
StartNewRun( nil, { StartingBiome = "Tartarus" } )
check( "missing settings file ignored", seen.StartingBiome == "Tartarus" )

StartNewRun = vanillaStartNewRun
S.wrapStartNewRun()
check( "wrapped again after RunLogic.lua reruns", StartNewRun == S.startNewRunWrapper )

io.stdout:write( ( failures == 0 and "all passed" or ( failures .. " failed" ) ) .. "\n" )
os.exit( failures == 0 and 0 or 1 )
