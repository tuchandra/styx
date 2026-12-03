-- Desktop check for Modloader's LoadPackages wrapper (modloader/modloader.lua, S.installPackageHooks). The wrapper
-- only renames plugins_data paths to bare package names; every other call must reach the engine untouched, whatever
-- its shape. A wrapper error in a presentation thread stalls the game (docs/pitfalls.md, "Wrappers around engine
-- functions"). With VANILLA_SCRIPTS, also runs every vanilla LoadPackages call written with literal arguments.
--
-- Usage: ~/.local/lua52/bin/lua tools/test_package_hooks.lua [VANILLA_SCRIPTS]
-- Results go to io.stdout: the modloader replaces print.

local vanillaScripts = arg[1]
local failures = 0
local function check( what, ok )
	io.stdout:write( ( ok and "ok   " or "FAIL " ) .. what .. "\n" )
	if not ok then failures = failures + 1 end
end

local received, calls = nil, 0
local function engineLoadPackages( args )
	received, calls = args, calls + 1
	return "result"
end

local root = "/nonexistent/Content/Scripts/Modloader"
ModloaderEmit = function() end
ModloaderRoot = root
LoadPackages = engineLoadPackages
local modloaderPath = arg[0]:gsub( "tools/test_package_hooks%.lua$", "modloader/modloader.lua" )
assert( loadfile( modloaderPath ) )()
local S = Modloader

S.installPackageHooks()
local wrapper = LoadPackages
S.installPackageHooks()
check( "wrapped once", wrapper ~= engineLoadPackages and LoadPackages == wrapper and S.baseLoadPackages == engineLoadPackages )

-- Runs one call through the wrapper; returns whether it raised, and what the engine got.
local function run( args )
	received, calls = nil, 0
	local ok, result = pcall( LoadPackages, args )
	return ok, result
end
local function passesThrough( what, args )
	local ok, result = run( args )
	check( what .. ": reaches the engine untouched", ok and calls == 1 and received == args and result == "result" )
end
local function same( a, b )
	if #a ~= #b then return false end
	for i = 1, #a do if a[i] ~= b[i] then return false end end
	return true
end
local function renamedTo( what, args, names )
	local ok, result = run( args )
	check( what .. ": renamed", ok and calls == 1 and type( received ) == "table" and received ~= args
		and received.Name == nil and type( received.Names ) == "table" and same( received.Names, names )
		and received.IgnoreAssert == args.IgnoreAssert and result == "result" )
end

-- Every shape vanilla uses (grep 'LoadPackages' in Content/Scripts).
passesThrough( "Name string", { Name = "Chronos" } )
passesThrough( "Name string, IgnoreAssert", { Name = "TrialUpgrade", IgnoreAssert = true } )
passesThrough( "Names list", { Names = { "ZeusUpgrade", "HeraUpgrade" } } )
passesThrough( "Names list, IgnoreAssert first", { IgnoreAssert = true, Names = { "Chaos" } } )
passesThrough( "Names string (Chronos death taunt)", { Names = "Chronos", IgnoreAssert = true } )
passesThrough( "Names empty list", { Names = {} } )

-- Plugins' plugins_data paths become bare names, in each shape.
local dataPath = root .. "/plugins_data/NikkelM-Zagreus_Journey/ModsNikkelMHadesBiomesFx"
renamedTo( "Name path", { Name = dataPath, IgnoreAssert = true }, { "ModsNikkelMHadesBiomesFx" } )
renamedTo( "Names list with a path", { Names = { "Chaos", dataPath } }, { "Chaos", "ModsNikkelMHadesBiomesFx" } )
renamedTo( "Names string path", { Names = dataPath }, { "ModsNikkelMHadesBiomesFx" } )
renamedTo( "Windows separators", { Name = root .. "\\plugins_data\\X\\Pkg" }, { "Pkg" } )
passesThrough( "path outside plugins_data", { Name = root .. "/plugins/X/Pkg" } )

-- Shapes nobody passes today: the engine decides what they mean, not the wrapper.
passesThrough( "no names", {} )
passesThrough( "only IgnoreAssert", { IgnoreAssert = true } )
passesThrough( "Names number", { Names = 5 } )
passesThrough( "Name list", { Name = { "Chronos" } } )
passesThrough( "Names list with a non-string", { Names = { "Chronos", 7 } } )
passesThrough( "Names list with a hole", { Names = { "Chronos", nil, "Chaos" } } )
passesThrough( "Name and Names", { Name = "Chaos", Names = { "Chronos" } } )
for _, value in ipairs( { "Chronos", 5, true } ) do
	local ok, result = run( value )
	check( "argument " .. type( value ) .. ": reaches the engine untouched", ok and calls == 1 and received == value and result == "result" )
end
local ok = run( nil )
check( "no argument: reaches the engine untouched", ok and calls == 1 and received == nil )

-- Vanilla's own calls. Arguments that read a variable or field can't run here and are counted, not run;
-- the data they read (e.g. obstacle.LoadPackages, trait.PackageNames) holds lists in vanilla.
if vanillaScripts ~= nil then
	local refuse = setmetatable( {}, { __index = function( _, key ) error( "reads " .. tostring( key ), 0 ) end } )
	local ran, skipped, broken = 0, 0, 0
	local files = assert( io.popen( "find '" .. vanillaScripts .. "' -name '*.lua' -not -path '*/Modloader/*'" ) )
	for file in files:lines() do
		local f = assert( io.open( file, "rb" ) )
		local text = f:read( "*a" )
		f:close()
		for literal in string.gmatch( text, "LoadPackages%s*%(%s*(%b{})" ) do
			local chunk = load( "return " .. literal, "=" .. file, "t", refuse )
			local built, args = false, nil
			if chunk ~= nil then
				built, args = pcall( chunk )
			end
			if built then
				ran = ran + 1
				local called, result = run( args )
				local good = called and calls == 1 and received == args and result == "result"
				if not good then
					broken = broken + 1
					io.stdout:write( "     " .. file:match( "[^/]+$" ) .. ": LoadPackages( " .. literal .. " )\n" )
				end
			else
				skipped = skipped + 1
			end
		end
	end
	files:close()
	check( string.format( "vanilla calls with literal arguments (%d run, %d read variables)", ran, skipped ),
		ran > 0 and broken == 0 )
end

io.stdout:write( failures == 0 and "all passed\n" or ( failures .. " failed\n" ) )
os.exit( failures == 0 and 0 or 1 )
