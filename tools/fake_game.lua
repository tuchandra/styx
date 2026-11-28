-- Desktop check for MacShim, run with Lua 5.2 (~/.local/lua52/bin/lua). Removes what the game's Lua lacks
-- (docs/history.md, stage 5 probe), stubs the few engine functions the plugins touch, then replays the engine's load order:
-- Main.lua (shim bootstrap at its top), RoomLogic.lua and an Import, a map load, then a StartOver call.
--
-- Usage: ~/.local/lua52/bin/lua tools/fake_game.lua SHIM_DIR

local root = assert( arg[1], "usage: fake_game.lua SHIM_DIR" )
local print, exit = print, os.exit

-- Match the game's globals.
for _, name in ipairs( { "io", "os", "require", "package", "loadstring", "unpack", "setfenv", "getfenv", "module" } ) do
	_G[name] = nil
end

local failures = 0
local function check( what, ok )
	print( ( ok and "ok   " or "FAIL " ) .. what )
	if not ok then failures = failures + 1 end
end
MacShimEmit = function( msg ) print( "shim | " .. msg ) end

-- Engine natives.
local packagesLoaded = {}
function LoadPackages( args ) table.insert( packagesLoaded, args.Name ) end
local imported = {}
function Import( name ) table.insert( imported, name ) end
local onAnyLoad = {}
function OnAnyLoad( args ) table.insert( onAnyLoad, args[1] ) end

-- Main.lua: the line stage 6 prepends, then a stand-in for the body.
MacShimRoot = root
local bootstrap = assert( loadfile( root .. "/macshim.lua" ) )
bootstrap()
MacShim.Start()
function thread( f, ... ) return f( ... ) end
function wait() end
MacShim.PostImport( "Main.lua" )

-- RoomLogic.lua: hooks at top and bottom, an Import in between.
MacShim.PreImport( "RoomLogic.lua" )
Import "UtilityLogic.lua"
RoomData = { F_Combat01 = {} }
CurrentRun = nil
local startOverArgs
function StartOver( args ) startOverArgs = args end
MacShim.PostImport( "RoomLogic.lua" )

-- A map load (ModUtil's LoadOnce and once_loaded.save run on OnAnyLoad).
for _, f in ipairs( onAnyLoad ) do f( { name = "Hub_PreRun" } ) end

-- Leaving the Training Grounds.
StartOver( {} )

check( "Import still reaches the engine", imported[1] == "UtilityLogic.lua" )
check( "all plugins loaded", MacShim.failures == 0 and #MacShim.rom.mods.loading_order == 8 )
check( "ModUtil global in game _G", type( ModUtil ) == "table" and type( ModUtil.Path ) == "table" )
check( "StartOver wrapped by ShimTest", startOverArgs ~= nil and startOverArgs.StartingRoomName == "F_Combat01" )
check( "log lines go through LoadPackages in game", #packagesLoaded == 0 )
local sjson = MacShim.rom.mods["SGG_Modding-SJSON"]
local decoded = sjson.decode( '{ Units = [ { Name = "A" InheritFrom = "B" } ] }' )
check( "SJSON decodes (LuLPeg)", decoded ~= nil and decoded.Units[1].Name == "A" )
local modfile = MacShim.io.open( MacShim.root .. "/plugins/SGG_Modding-ModUtil/modfile.txt" )
check( "virtual file read", modfile ~= nil and modfile:read( "*l" ) == "Load Priority 0" )
if failures > 0 then exit( 1 ) end
