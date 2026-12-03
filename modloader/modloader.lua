-- Modloader: a Lua stand-in for the parts of Hell2Modding that Zagreus' Journey and its dependencies use, for the
-- native Mac Hades II (vanilla Lua 5.2, no io/os/require, no native hooks).
--
-- Loaded by the line install.sh apply prepends to Scripts/Main.lua, with ModloaderRoot set to this folder's absolute path.
-- Mirrors ReturnOfModdingBase/Hell2Modding (see docs/history.md, stage 5):
--   * each plugin gets its own _ENV whose __index is plugin_G (a copy of _G's lowercase keys plus rom, io, os)
--   * rom.mods[guid] is that _ENV; plugins/<folder>/main.lua runs with it, in dependency order
--   * rom.on_import.pre/post fire around each game script load: Main.lua and RoomLogic.lua (loaded by the engine,
--     so install.sh edits them) and everything loaded through Import (wrapped below)
-- Text files that plugins read with io are generated offline as Lua files (vfs/, indexed by vfs_index.lua).

Modloader = Modloader or {}
local S = Modloader
S.root = ModloaderRoot
S.content = S.root:match( "^(.*)/Scripts/[^/]+$" )

-- Logging. Release builds stub out DebugPrint, so in-game we ask the engine to load a package that doesn't exist; it
-- logs the file name. Messages are buffered until RoomLogic.lua has loaded (LoadPackages is safe by then).
S.logBuffer = {}
S.canEmit = false
local function emit( msg )
	if ModloaderEmit ~= nil then
		return ModloaderEmit( msg )
	end
	local safe = string.gsub( msg, "[^%w%-]", "_" )
	for i = 1, #safe, 150 do
		( S.baseLoadPackages or LoadPackages )({ Name = "ModloaderLog_" .. string.sub( safe, i, i + 149 ),
			IgnoreAssert = true })
	end
end
function S.log( ... )
	local parts = {}
	for i = 1, select( "#", ... ) do
		parts[i] = tostring( select( i, ... ) )
	end
	local msg = table.concat( parts, " " )
	if S.canEmit then
		emit( msg )
	else
		table.insert( S.logBuffer, msg )
	end
end
function S.flushLog()
	S.canEmit = true
	for _, msg in ipairs( S.logBuffer ) do
		emit( msg )
	end
	S.logBuffer = {}
end

-- Stand-ins that don't do what Hell2Modding does (stubs, dropped writes, ignored results). The first use of each is
-- logged ("skip ..."), in game too, so a play log shows which ones the mod really reaches. The offline passes fail on
-- any skip that tools/build_allowlist.lua doesn't explain (docs/pitfalls.md, "Build checks").
S.skips = {}
S.skipOrder = {}
function S.skip( what, detail )
	local key = detail ~= nil and ( what .. " " .. tostring( detail ) ) or what
	if S.skips[key] then
		return
	end
	S.skips[key] = true
	table.insert( S.skipOrder, key )
	S.log( "skip", key )
end
local function stub( name, result )
	return function()
		S.skip( "stub", name )
		return result
	end
end

local function normalize( path )
	path = string.gsub( path, "\\", "/" )
	path = string.gsub( path, "/+", "/" )
	path = string.gsub( path, "/%./", "/" )
	return path
end

-- Virtual files: absolute path -> Lua file under vfs/ that returns the file's text.
S.vfs = {}
do
	local index = loadfile( S.root .. "/vfs_index.lua" )
	if index ~= nil then
		for path, file in pairs( index() ) do
			S.vfs[normalize( path )] = S.root .. "/vfs/" .. file
		end
	end
end
local function readVirtual( path )
	local file = S.vfs[normalize( path )]
	if file == nil then
		return nil
	end
	return loadfile( file )()
end
-- Files that exist in the game install but that Lua can't read (packages, videos, banks, installed sjson).
S.exists = {}
do
	local index = loadfile( S.root .. "/exists_index.lua" )
	if index ~= nil then
		for _, path in ipairs( index() ) do
			S.exists[normalize( path )] = true
		end
	end
end

-- io: read-only virtual files; writes are dropped.
local fileMethods = {}
fileMethods.__index = fileMethods
function fileMethods:read( format )
	if self.unrecorded ~= nil then
		-- Opening only to check a file exists is fine (the mod checks its ~1,700 files that way); reading isn't.
		S.skip( "vfs read of an unrecorded file, gave empty text", self.unrecorded )
	end
	format = format or "*l"
	format = string.gsub( format, "^%*", "" )
	-- Like real Lua, "*a" returns "" at end of file; the other formats return nil.
	if self.pos > #self.text and string.sub( format, 1, 1 ) ~= "a" then
		return nil
	end
	if string.sub( format, 1, 1 ) == "a" then
		local rest = string.sub( self.text, self.pos )
		self.pos = #self.text + 1
		return rest
	end
	local lineEnd = string.find( self.text, "\n", self.pos, true ) or ( #self.text + 1 )
	local line = string.sub( self.text, self.pos, lineEnd - 1 )
	self.pos = lineEnd + 1
	if string.sub( format, 1, 1 ) == "l" then
		line = string.gsub( line, "\r$", "" )
	end
	return line
end
function fileMethods:lines()
	return function() return self:read( "*l" ) end
end
function fileMethods:write() return self end
function fileMethods:close() return true end
function fileMethods:flush() return self end
function fileMethods:seek() return self.pos - 1 end

S.io = {}
function S.io.open( path, mode )
	mode = mode or "r"
	if string.sub( mode, 1, 1 ) ~= "r" then
		S.skip( "io write dropped", path )
		return setmetatable( { text = "", pos = 1 }, fileMethods )
	end
	local text = readVirtual( path )
	if text == nil and S.exists[normalize( path )] then
		-- Installed, but the build didn't record its content (the runtime pass only sees the main-menu load).
		return setmetatable( { text = "", pos = 1, unrecorded = path }, fileMethods )
	end
	if text == nil then
		S.skip( "vfs miss", path )
		return nil, path .. ": No such file or directory (Modloader vfs)"
	end
	return setmetatable( { text = text, pos = 1 }, fileMethods )
end
function S.io.lines( path )
	local file = assert( S.io.open( path ) )
	return file:lines()
end
S.io.write = stub( "io.write" )

-- The game's Lua has no os. os.clock rises a little on each call, so a busy-wait on it ends (Zagreus' Journey's
-- FirstTimeSetup.lua:29-30 retries a copy that way); the mod only uses it otherwise to time its own loading.
S.clockTicks = 0
S.os = {
	clock = function()
		S.skip( "stub", "os.clock" )
		S.clockTicks = S.clockTicks + 1
		return S.clockTicks / 1000
	end,
	time = stub( "os.time", 0 ),
	date = stub( "os.date", "" ),
	remove = stub( "os.remove", true ),
	rename = stub( "os.rename", true ),
	getenv = stub( "os.getenv" ),
}

-- require: standard libraries (as package.loaded has them) and modules registered in S.preload.
S.preload = {}
local stdlibs = { string = string, table = table, math = math, debug = debug, coroutine = coroutine, bit32 = bit32,
	utf8 = utf8, io = S.io, os = S.os, _G = _G }
local function modloaderRequire( name )
	if stdlibs[name] ~= nil then
		return stdlibs[name]
	end
	local loader = S.preload[name]
	if loader == nil then
		error( "module '" .. tostring( name ) .. "' not found (Modloader has no require)", 2 )
	end
	return loader( name )
end
-- SJSON's decoder needs LPeg (a C library Hell2Modding bundles); LuLPeg is a pure Lua port (docs/history.md, stage 6).
S.preload.lpeg = function()
	-- LuLPeg captures require when it loads (for string/table/math), so give it plugin_G.
	local chunk = assert( loadfile( S.root .. "/lulpeg.lua", "t", S.pluginG ) )
	local lpeg = chunk()
	stdlibs.lpeg = lpeg
	return lpeg
end

-- rom
local rom = {}
S.rom = rom
rom.game = _G
-- Lovely patches to game scripts refer to rom.mods, so Hell2Modding's rom is a game global too.
_G.rom = rom

rom.log = {}
function rom.log.info( ... ) S.log( "info", ... ) end
function rom.log.warning( ... ) S.log( "warning", ... ) end
-- Debug lines are too many to log in-game (each is a file open), except Zagreus' Journey's "[Script Loading]" steps,
-- which get the Lua heap size: they show where memory goes (docs/history.md, stage 7).
S.debugPattern = "^%[Script Loading%]"
function rom.log.debug( msg, ... )
	if type( msg ) == "string" and string.find( msg, S.debugPattern ) then
		S.log( "debug", S.memory(), msg, ... )
	end
end
function rom.log.error( arg, level )
	S.log( "error", arg )
	error( arg, ( level or 1 ) + 1 )
end
rom.log.refresh_filters = stub( "rom.log.refresh_filters" )

rom.path = {}
-- Like ReturnOfModdingBase's path.cpp (std::filesystem::path /=): non-string arguments are skipped, and an absolute
-- part replaces what came before. GodsAPI, SharedKeepsakePort and the OST mod pass rom.paths.Content uncalled, so
-- their paths are relative, as under Hell2Modding. Their sjson hooks still fire there: hooks match by substring.
function rom.path.combine( ... )
	local res = ""
	for i = 1, select( "#", ... ) do
		local part = select( i, ... )
		if type( part ) == "number" then
			part = tostring( part )
		end
		if type( part ) == "string" then
			part = normalize( part )
			if res == "" or string.sub( part, 1, 1 ) == "/" then
				res = part
			elseif part ~= "" then
				res = res .. "/" .. part
			end
		end
	end
	return normalize( res )
end
function rom.path.get_parent( path )
	return ( string.match( normalize( path ), "^(.*)/[^/]*$" ) ) or ""
end
function rom.path.filename( path )
	return ( string.match( normalize( path ), "([^/]*)$" ) )
end
function rom.path.stem( path )
	local name = rom.path.filename( path )
	return ( string.match( name, "^(.*)%.[^.]*$" ) ) or name
end
rom.path.create_directory = stub( "rom.path.create_directory", true )
function rom.path.exists( path )
	path = normalize( path )
	local found = S.vfs[path] ~= nil or S.exists[path] ~= nil or loadfile( path ) ~= nil
	if not found then
		S.skip( "path not found", path )
	end
	return found
end
function rom.path.copy_file( src, dest )
	S.skip( "stub", "rom.path.copy_file" )
	return false, "Modloader can't copy files in-game"
end
function rom.path.get_files() S.skip( "stub", "rom.path.get_files" ) return {} end
function rom.path.get_directories() S.skip( "stub", "rom.path.get_directories" ) return {} end
rom.path.add_file_watcher = stub( "rom.path.add_file_watcher" )

rom.paths = {}
function rom.paths.Content() return S.content end
function rom.paths.config() return S.root .. "/config" end
function rom.paths.plugins() return S.root .. "/plugins" end
function rom.paths.plugins_data() return S.root .. "/plugins_data" end
function rom.paths.GameInstall() return string.match( S.content, "^(.*)/[^/]+$" ) end

S.preImport = {}
S.postImport = {}
rom.on_import = {}
function rom.on_import.pre( callback ) table.insert( S.preImport, callback ) end
function rom.on_import.post( callback ) table.insert( S.postImport, callback ) end

rom.gui = {}
rom.gui.add_always_draw_imgui = stub( "rom.gui.add_always_draw_imgui" )
rom.gui.add_imgui = stub( "rom.gui.add_imgui" )
rom.gui.add_to_menu_bar = stub( "rom.gui.add_to_menu_bar" )
rom.gui.is_open = stub( "rom.gui.is_open", false )
rom.gui.toggle = stub( "rom.gui.toggle" )

-- sjson hooks need the engine's file reader; record them (an offline step applies them) and log anything else.
-- S.sjsonHookOrder keeps registration order across paths: Hell2Modding runs every hook whose path is contained in the
-- file's path (check_path in data.cpp), in the order registered, so one file can get hooks from several paths.
S.sjsonHooks = {}
S.sjsonHookOrder = {}
rom.data = {}
function rom.data.on_sjson_read_as_string( callback, path )
	path = normalize( path )
	S.sjsonHooks[path] = S.sjsonHooks[path] or {}
	table.insert( S.sjsonHooks[path], callback )
	table.insert( S.sjsonHookOrder, { path = path, callback = callback } )
end
rom.data.SJSON_DATA_DIR_NAME = "Hell2Modding-SJSON"
-- Hell2Modding hands these files to the engine; on Mac the stage script copies them into Content instead.
S.registered = { sjson = {}, plugin = {} }
function rom.data.register_sjson_file( path )
	table.insert( S.registered.sjson, normalize( path ) )
	return true
end
function rom.data.register_plugin_file( name, path )
	table.insert( S.registered.plugin, { name = name, path = normalize( path ) } )
	return true
end
-- Only used as keys for load_package_overrides_set (names, which enginepatch interns itself), so the name is enough.
function rom.data.get_hash_guid_from_string( name ) return name end
S.packageOverrides = {}
function rom.data.load_package_overrides_set( name, overrides )
	S.packageOverrides[name] = overrides
end
setmetatable( rom.data, { __index = function( _, key )
	return function()
		S.skip( "stub", "rom.data." .. tostring( key ) )
	end
end } )

S.audioBanks = {}
rom.audio = {}
-- Hell2Modding calls sgg::AudioManager::LoadBank with a path override. The engine loads Audio/Desktop/<Name>.bank
-- whenever it loads a package <Name> (even one with no .pkg), so the build places every bank the mod loads
-- there and this loads it by name. The base (unwrapped) LoadPackages skips the mod's LoadPackages wrapper.
function rom.audio.load_bank( path )
	table.insert( S.audioBanks, normalize( path ) )
	local name = string.gsub( rom.path.filename( path ), "%.bank$", "" )
	local load = S.baseLoadPackages or LoadPackages
	if load == nil then
		S.log( "rom.audio.load_bank before LoadPackages exists", name )
		return false
	end
	S.log( "rom.audio.load_bank", name )
	load( { Name = name, IgnoreAssert = true } )
	return true
end
-- enginepatch provides the tether solver (docs/how-it-works.md) as the global EnginepatchTethers; without it
-- (offline passes, or a launch without enginepatch), the calls are logged and skipped.
if type( EnginepatchTethers ) == "table" then
	rom.tethers = EnginepatchTethers
	S.log( "rom.tethers from enginepatch" )
else
	rom.tethers = {}
	rom.tethers.add = stub( "rom.tethers.add", false )
	rom.tethers.remove = stub( "rom.tethers.remove", false )
	rom.tethers.remove_all = stub( "rom.tethers.remove_all" )
	rom.tethers.clear_all = stub( "rom.tethers.clear_all" )
end
rom.inputs = {}
rom.inputs.enable_vanilla_debug_keybinds = stub( "rom.inputs.enable_vanilla_debug_keybinds" )
rom.inputs.on_key_pressed = stub( "rom.inputs.on_key_pressed" )
-- ImGui should only be called from GUI callbacks, which never run here; a skip shows if anything else calls it.
rom.ImGui = setmetatable( {}, { __index = function( _, key )
	return stub( "rom.ImGui." .. tostring( key ) )
end } )
for _, name in ipairs( { "ImGuiCol", "ImGuiTreeNodeFlags", "ImGuiWindowFlags", "ImGuiCond", "ImGuiKey",
	"ImGuiInputTextFlags", "ImGuiStyleVar", "ImGuiComboFlags", "ImGuiSelectableFlags" } ) do
	rom[name] = setmetatable( {}, { __index = function() return 0 end } )
end

-- Chalk needs rom.config.config_file and rom.toml. Config lives in memory: plugins get config.lua's defaults.
local configEntry = {}
configEntry.__index = configEntry
function configEntry:get() return self.value end
function configEntry:set( value ) self.value = value end

-- Saved values come from config_values.lua (written by the offline install pass), keyed by file name, then
-- "section|key". Values a plugin sets are kept in S.configFiles so the offline pass can save them.
S.configValues = {}
do
	local values = loadfile( S.root .. "/config_values.lua" )
	if values ~= nil then
		S.configValues = values()
	end
end

-- Launcher settings (launcher/, docs/settings-and-debugging.md): a Lua file outside Content that the launcher app writes, at the
-- path install.sh apply puts in ModloaderSettings. Read fresh each time, so a change applies without reinstalling:
--   return { config = { ["<plugin>.cfg"] = { ["section|key"] = value } } }
-- config overrides config_values.lua when plugins load (so at launch).
function S.readSettings()
	if ModloaderSettings == nil then
		return {}
	end
	local chunk = loadfile( ModloaderSettings, "t", {} )
	if chunk == nil then
		return {}
	end
	local ok, settings = pcall( chunk )
	if not ok or type( settings ) ~= "table" then
		S.log( "launcher settings unreadable", tostring( settings ) )
		return {}
	end
	return settings
end
do
	local settings = S.readSettings()
	local overrides = settings.config
	S.log( "launcher settings", ModloaderSettings ~= nil and loadfile( ModloaderSettings ) ~= nil and "found" or "none" )
	if type( overrides ) == "table" then
		for name, values in pairs( overrides ) do
			S.configValues[name] = S.configValues[name] or {}
			for key, value in pairs( values ) do
				S.configValues[name][key] = value
			end
		end
	end
end
S.configFiles = {}
local configFile = {}
configFile.__index = configFile
function configFile:new( path )
	local name = rom.path.filename( path )
	local file = setmetatable( { config_file_path = path, entries = {}, name = name }, configFile )
	S.configFiles[name] = file
	return file
end
function configFile:bind( section, key, default )
	for definition, entry in pairs( self.entries ) do
		if definition.section == section and definition.key == key then
			return entry
		end
	end
	local value = default
	local saved = S.configValues[self.name]
	if saved ~= nil and saved[section .. "|" .. key] ~= nil then
		value = saved[section .. "|" .. key]
	end
	local entry = setmetatable( { value = value }, configEntry )
	self.entries[{ section = section, key = key }] = entry
	return entry
end
function S.configSnapshot()
	local snapshot = {}
	for name, file in pairs( S.configFiles ) do
		snapshot[name] = {}
		for definition, entry in pairs( file.entries ) do
			snapshot[name][definition.section .. "|" .. definition.key] = entry.value
		end
	end
	return snapshot
end
function configFile:remove( section, key )
	for definition in pairs( self.entries ) do
		if definition.section == section and definition.key == key then
			self.entries[definition] = nil
		end
	end
end
configFile.save = stub( "config file save" )
configFile.reload = stub( "config file reload" )
rom.config = { config_file = configFile }
rom.toml = {}
function rom.toml.decodeFromFile( path ) error( "Modloader has no toml: " .. tostring( path ) ) end

S.allLoaded = {}
rom.mods = {}
rom.mods.loading_order = {}
function rom.mods.on_all_mods_loaded( callback ) table.insert( S.allLoaded, callback ) end

-- plugin_G, built the way Hell2Modding does (hades_lua.hpp): _G's keys that don't start with an uppercase letter,
-- plus rom. Modloader adds the io/os/require that Hell2Modding plugins get from a full Lua.
local pluginG = {}
for k, v in pairs( _G ) do
	if type( k ) ~= "string" or not string.match( k, "^%u" ) then
		pluginG[k] = v
	end
end
pluginG.rom = rom
pluginG.io = S.io
pluginG.os = S.os
pluginG.require = modloaderRequire
-- The game's print goes nowhere, and Zagreus' Journey prints its errors (Scripts/Meta/Utils.lua:7). Hell2Modding
-- replaces print for the whole Lua state (ReturnOfModdingBase log.cpp). Plugins that use ENVY's import_as_fallback(rom.game)
-- look print up in the game's _G first, so pluginG alone isn't enough.
pluginG.print = function( ... ) S.log( "print", ... ) end
_G.print = pluginG.print
pluginG._G = pluginG
S.pluginG = pluginG

-- sjson decode cache. LuLPeg needs ~150 MB of garbage to decode the mod's 1 MB of Hades 1 sjson, and the game's Lua
-- runs out of memory ("not enough memory"; docs/history.md, stage 7). The offline runtime pass records each decode's input and
-- result (decoded/NNNN.lua: { text = ..., value = ... }, indexed by text length in decoded_index.lua); here a decode of
-- the same text loads the saved table instead (a fresh copy each time). Virtual files lose \r (Lua long strings turn
-- CRLF into LF), so texts are compared without it.
local function stripCR( text )
	return ( string.gsub( text, "\r\n?", "\n" ) )
end
S.stripCR = stripCR
S.decodedIndex = {}
do
	local index = loadfile( S.root .. "/decoded_index.lua" )
	if index ~= nil then
		S.decodedIndex = index()
	end
end
local function sjsonObject( t, order )
	return setmetatable( t, { __sjsontype = "object", __sjsonorder = order } )
end
local sjsonArrayMeta = { __sjsontype = "array" }
local function sjsonArray( t )
	return setmetatable( t, sjsonArrayMeta )
end
function S.wrapSjsonDecode( env )
	local decode = env.decode
	env.decode = function( text, ... )
		if type( text ) == "string" then
			local key = stripCR( text )
			for _, file in ipairs( S.decodedIndex[#key] or {} ) do
				local chunk = loadfile( S.root .. "/decoded/" .. file )
				local entry = chunk and chunk( sjsonObject, sjsonArray )
				if entry ~= nil and entry.text == key then
					return entry.value
				end
			end
			if S.recordDecode == nil and #key > 4096 then
				S.log( "sjson decode cache miss", #key )
			end
		end
		local results = table.pack( decode( text, ... ) )
		if S.recordDecode ~= nil and type( text ) == "string" then
			S.recordDecode( text, results[1] )
		end
		return table.unpack( results, 1, results.n )
	end
end

S.failures = 0
local function memory()
	return string.format( "%.0fMB", collectgarbage( "count" ) / 1024 )
end
S.memory = memory
local function report( what, ok, err )
	if not ok then
		S.failures = S.failures + 1
		S.log( "FAILED", what, memory(), err )
	end
	return ok
end

function S.loadPlugin( info )
	local folder = S.root .. "/plugins/" .. info.folder
	local env = setmetatable( {}, { __index = pluginG } )
	local depsNoVersion = {}
	for i, dep in ipairs( info.dependencies ) do
		depsNoVersion[i] = string.match( dep, "^(.-)%-%d+%.%d+%.%d+$" ) or dep
	end
	env._PLUGIN = {
		guid = info.guid,
		version = info.version,
		dependencies = info.dependencies,
		dependencies_no_version_number = depsNoVersion,
		plugins_mod_folder_path = folder,
		config_mod_folder_path = S.root .. "/config/" .. info.guid,
		plugins_data_mod_folder_path = S.root .. "/plugins_data/" .. info.guid,
		sjson_data_path = S.root .. "/plugins_data/" .. info.guid .. "/Hell2Modding-SJSON",
	}
	rom.mods[info.guid] = env
	table.insert( rom.mods.loading_order, info.guid )
	local chunk, err = loadfile( folder .. "/main.lua", "t", env )
	if not report( info.guid .. " loadfile", chunk ~= nil, err ) then
		return false
	end
	local ok, runErr = xpcall( chunk, debug.traceback )
	if report( info.guid .. " main.lua", ok, runErr ) then
		S.log( "loaded", info.guid, memory() )
		if info.guid == "SGG_Modding-SJSON" then
			S.wrapSjsonDecode( env )
		end
	end
	return ok
end

local function fire( callbacks, name, kind )
	for _, callback in ipairs( callbacks ) do
		local ok, err = xpcall( callback, debug.traceback, name )
		report( kind .. " " .. name, ok, err )
		if ok and err ~= nil and kind == "pre" then
			-- Hell2Modding can set the script's _ENV from a pre-import result; nothing here needs it yet.
			S.skip( "pre-import env ignored", name )
		end
	end
end
function S.PreImport( name )
	fire( S.preImport, name, "pre" )
end
-- Packages. Hell2Modding's load_package_overrides_set makes the native sgg::GameAssetManager::LoadPackage load a
-- list in place of one package. On Mac enginepatch does the same (enginepatch/package_overrides.c), from package_overrides.tsv,
-- which the offline build writes from S.packageOverrides. That covers every load, including the map group package the
-- engine loads natively before building a map. Plugins that load a package by its plugins_data path get the bare name
-- here; install.sh puts the file in Content/Packages.
local function packageName( name )
	if type( name ) == "string" and string.sub( normalize( name ), 1, #S.root + 14 ) == S.root .. "/plugins_data/" then
		return rom.path.filename( name )
	end
	return name
end
function S.installPackageHooks()
	if S.baseLoadPackages ~= nil or LoadPackages == nil then
		return
	end
	local base = LoadPackages
	S.baseLoadPackages = base
	-- Any call it doesn't need to change goes to the engine untouched (tools/test_package_hooks.lua). Vanilla passes
	-- Name = "x", Names = { ... }, and also Names = "x" (RoomPresentation.lua, Chronos and Chaos death taunts).
	LoadPackages = function( args )
		if type( args ) ~= "table" then
			return base( args )
		end
		local names = args.Names
		if names == nil then
			names = { args.Name }
		elseif type( names ) ~= "table" then
			names = { names }
		end
		local renamed, changed = {}, false
		for i, name in ipairs( names ) do
			renamed[i] = packageName( name )
			changed = changed or renamed[i] ~= name
		end
		if not changed then
			return base( args )
		end
		local copy = {}
		for k, v in pairs( args ) do copy[k] = v end
		copy.Name, copy.Names = nil, renamed
		return base( copy )
	end
end

-- debug.lua startRoom: start a Zagreus' Journey run in that room's region, the way the mod's own region trials
-- do (BountyData.lua, ModsNikkelMHadesBiomes_BasePackageBountyBiome*): StartingBiome plus RunOverrides that mark the
-- earlier regions as reached. Only the mod's run door is redirected: StartOver passes StartingBiome = "Tartarus" and
-- no room name or bounty. Wrapped again whenever RunLogic.lua reruns (profile loads redefine StartNewRun).
S.regionsBefore = {
	Asphodel = { "Tartarus" },
	Elysium = { "Tartarus", "Asphodel" },
	Styx = { "Tartarus", "Asphodel", "Elysium" },
}
-- debug.lua heroHealth = n, heroMana = n: at each run start, raise Melinoë's max life and magic to n and fill them,
-- through the hidden traits a room's max-life and max-magic rewards add (TraitData.lua RoomRewardMaxHealthTrait),
-- so the game's own max-health checks keep them.
function S.applyHeroBoost( debug )
	local hero = CurrentRun ~= nil and CurrentRun.Hero or nil
	if hero == nil then
		return
	end
	local boosts = {
		{ want = debug.heroHealth, trait = "RoomRewardMaxHealthTrait", property = "MaxHealth" },
		{ want = debug.heroMana, trait = "RoomRewardMaxManaTrait", property = "MaxMana" },
	}
	for _, boost in ipairs( boosts ) do
		local have = hero[boost.property] or 0
		if type( boost.want ) == "number" and boost.want > have then
			local data = GetProcessedTraitData({ Unit = hero, TraitName = boost.trait })
			data.PropertyChanges[1].ChangeValue = boost.want - have
			AddTraitToHero({ TraitData = data })
			S.log( "debug switch:", boost.property, have, "->", hero[boost.property] )
		end
	end
	hero.Health = hero.MaxHealth
	hero.Mana = hero.MaxMana
end
-- The region time limit vow (BiomeSpeedShrineUpgrade) only adds time in a region's first room (RoomLogic.lua,
-- BiomeStartRoom), so a run started in a later room would begin at 0:00 and lose life from the first second.
function S.startRoomBiomeTime()
	if CurrentRun == nil or GetNumShrineUpgrades == nil or GetNumShrineUpgrades( "BiomeSpeedShrineUpgrade" ) <= 0 then
		return
	end
	local extra = MetaUpgradeData.BiomeSpeedShrineUpgrade.ChangeValue
	if extra ~= nil and ( CurrentRun.BiomeTime or 0 ) <= 0 then
		CurrentRun.BiomeTime = extra
		S.log( "debug switch: startRoom region timer", extra )
	end
end
function S.wrapStartNewRun()
	if StartNewRun == nil or StartNewRun == S.startNewRunWrapper then
		return
	end
	local base = StartNewRun
	S.startNewRunWrapper = function( prevRun, args )
		-- debug.lua startRoom = "<room name>": the run starts in that room, e.g. "X_Boss01" (the Bone Hydra).
		local room = S.readDebug().startRoom
		local roomData = type( room ) == "string" and RoomData ~= nil and RoomData[room] or nil
		local region, before
		if roomData ~= nil and ( roomData.RoomSetName == "Tartarus" or S.regionsBefore[roomData.RoomSetName] ~= nil ) then
			region = roomData.RoomSetName
			before = S.regionsBefore[region] or {}
		else
			room = nil
		end
		if before ~= nil and type( args ) == "table" and args.StartingBiome == "Tartarus" and args.RoomName == nil
			and args.ActiveBounty == nil then
			local overrides = {}
			for k, v in pairs( args.RunOverrides or {} ) do overrides[k] = v end
			overrides.EnteredBiomes = #before
			overrides.BiomesReached = {}
			for _, biome in ipairs( before ) do overrides.BiomesReached[biome] = true end
			args.StartingBiome = region
			args.RunOverrides = overrides
		else
			room = nil
		end
		local run
		if room ~= nil then
			-- Not args.RoomName: that skips ChooseStartingRoom, where the mod marks the run as modded
			-- (ModsNikkelMHadesBiomesIsModdedRun; without it, e.g. dead Hydra heads keep their necks). Instead the
			-- first room created (ChooseStartingRoom's) becomes this one.
			S.log( "debug switch: run starts in room", room )
			local createRoom = CreateRoom
			CreateRoom = function( _, ... )
				CreateRoom = createRoom
				return createRoom( RoomData[room], ... )
			end
			local ok, result = pcall( base, prevRun, args )
			CreateRoom = createRoom
			if not ok then error( result, 0 ) end
			run = result
			S.startRoomBiomeTime()
		else
			run = base( prevRun, args )
		end
		local ok, err = pcall( S.applyHeroBoost, S.readDebug() )
		if not ok then S.log( "debug heroHealth/heroMana failed:", tostring( err ) ) end
		return run
	end
	StartNewRun = S.startNewRunWrapper
end

-- Debug switches for reproducing rendering differences on purpose (docs/settings-and-debugging.md). Off unless the file
-- debug.lua exists next to the launcher's settings.lua:
--   return { outlineEnemies = true, flashEnemies = true }
-- Read at each enemy setup, so a change applies from the next room.
function S.readDebug()
	if ModloaderSettings == nil then
		return {}
	end
	local chunk = loadfile( string.gsub( ModloaderSettings, "[^/]+$", "debug.lua" ), "t", {} )
	if chunk == nil then
		return {}
	end
	local ok, debug = pcall( chunk )
	return ok and type( debug ) == "table" and debug or {}
end
S.debugLogged = {}
local function debugLogOnce( what, name )
	local key = what .. " " .. tostring( name )
	if not S.debugLogged[key] then
		S.debugLogged[key] = true
		S.log( "debug switch:", key )
	end
end
function S.wrapSetupUnit()
	if SetupUnit == nil or SetupUnit == S.setupUnitWrapper then
		return
	end
	local base = SetupUnit
	S.setupUnitWrapper = function( unit, ... )
		local results = table.pack( base( unit, ... ) )
		local debug = S.readDebug()
		if type( unit ) == "table" and unit.ObjectId ~= nil and CurrentRun ~= nil and unit ~= CurrentRun.Hero then
			if debug.outlineEnemies then
				AddOutline({ Id = unit.ObjectId, R = 255, G = 0, B = 255, Opacity = 0.9, Thickness = 3, Threshold = 0.6 })
				debugLogOnce( "outline", unit.Name )
			end
			if debug.flashEnemies then
				debugLogOnce( "flash", unit.Name )
				thread( function()
					while not unit.IsDead and S.readDebug().flashEnemies do
						Flash({ Id = unit.ObjectId, Speed = 2, MinFraction = 0, MaxFraction = 0.9, Color = Color.White, Duration = 0.5 })
						wait( 2 )
					end
				end )
			end
		end
		return table.unpack( results, 1, results.n )
	end
	SetupUnit = S.setupUnitWrapper
end

-- debug.lua explainItems = { "<WorldUpgrade name>", … }: when the Cauldron opens, log each of the item's
-- GameStateRequirements as pass or fail, to see why an incantation doesn't show up.
local function describeRequirement( req )
	local parts = {}
	for _, key in ipairs( { "Path", "PathTrue", "PathFalse", "PathFromArgs" } ) do
		if type( req[key] ) == "table" then table.insert( parts, key .. "=" .. table.concat( req[key], "." ) ) end
	end
	for _, key in ipairs( { "HasAll", "HasAny", "HasNone" } ) do
		if type( req[key] ) == "table" then table.insert( parts, key .. "=" .. table.concat( req[key], "," ) ) end
	end
	if req.CountOf ~= nil then table.insert( parts, "CountOf(" .. #req.CountOf .. " names)" ) end
	if req.Comparison ~= nil then table.insert( parts, tostring( req.Comparison ) .. tostring( req.Value ) ) end
	if req.OrRequirements ~= nil then table.insert( parts, "OrRequirements" ) end
	return table.concat( parts, " " )
end
function S.explainItems( names )
	for _, name in ipairs( names ) do
		local data = WorldUpgradeData ~= nil and WorldUpgradeData[name]
		if data == nil then
			S.log( "debug explain:", name, "no WorldUpgradeData" )
		else
			local added = GameState ~= nil and GameState.WorldUpgradesAdded and GameState.WorldUpgradesAdded[name]
			S.log( "debug explain:", name, "added", tostring( added ), "all", tostring( IsGameStateEligible( data, data.GameStateRequirements or {} ) ) )
			for i, req in ipairs( data.GameStateRequirements or {} ) do
				local ok = IsGameStateEligible( data, { req } )
				S.log( "debug explain:", name, "#" .. i, ok and "pass" or "FAIL", describeRequirement( req ) )
			end
		end
	end
end
function S.wrapGhostAdmin()
	if OpenGhostAdminScreen == nil or OpenGhostAdminScreen == S.ghostAdminWrapper then
		return
	end
	local base = OpenGhostAdminScreen
	S.ghostAdminWrapper = function( ... )
		local names = S.readDebug().explainItems
		if type( names ) == "table" then
			local ok, err = pcall( S.explainItems, names )
			if not ok then S.log( "debug explain failed:", tostring( err ) ) end
		end
		return base( ... )
	end
	OpenGhostAdminScreen = S.ghostAdminWrapper
end

function S.PostImport( name )
	if name == "RoomLogic.lua" then
		-- Most plugin work (ModUtil's once_loaded.game) runs now; start it with no garbage (docs/history.md, stage 7: memory cap).
		-- and collect eagerly while it runs: it leaves ~3x its live data as garbage.
		collectgarbage()
		S.log( "RoomLogic.lua loaded", memory() )
		S.gcPause = collectgarbage( "setpause", 100 )
		S.gcStepmul = collectgarbage( "setstepmul", 400 )
	end
	fire( S.postImport, name, "post" )
	if name == "RoomLogic.lua" then
		collectgarbage( "setpause", S.gcPause )
		collectgarbage( "setstepmul", S.gcStepmul )
		collectgarbage()
		S.log( "post-import RoomLogic.lua done", memory() )
	end
	if name == "RoomLogic.lua" then
		S.installPackageHooks()
		S.wrapStartNewRun()
		S.wrapSetupUnit()
		S.wrapGhostAdmin()
		if not S.canEmit then
			S.flushLog()
		end
	end
end

-- Scripts loaded through Import fire the same hooks Hell2Modding's ScriptManager::Load hook does.
function S.wrapImport()
	if S.baseImport ~= nil or Import == nil then
		return
	end
	S.baseImport = Import
	Import = function( name, ... )
		S.PreImport( name )
		local results = table.pack( S.baseImport( name, ... ) )
		S.PostImport( name )
		return table.unpack( results, 1, results.n )
	end
end

function S.Start()
	if S.started then
		return
	end
	S.started = true
	S.log( "start", _VERSION, "root", S.root )
	local list, err = loadfile( S.root .. "/plugins.lua" )
	if not report( "plugins.lua", list ~= nil, err ) then
		return
	end
	for _, info in ipairs( list() ) do
		S.loadPlugin( info )
	end
	for _, callback in ipairs( S.allLoaded ) do
		report( "on_all_mods_loaded", xpcall( callback, debug.traceback ) )
	end
	S.wrapImport()
	S.PreImport( "Main.lua" )
end
