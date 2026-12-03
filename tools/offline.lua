-- Offline passes for Modloader, run with desktop Lua 5.2 (~/.local/lua52/bin/lua). They load the same Modloader build
-- the game will load, at the same virtual paths, but with real file access: reads come from the Hades II/Hades 1
-- installs, and every write lands in STAGING (never in a game folder).
--
--   install  Runs the plugins' first-time setup (Zagreus' Journey copies Hades 1 files and writes sjson files) and
--            then applies every recorded sjson hook to the vanilla file, the way Hell2Modding does as the engine reads
--            it. Writes STAGING/manifest.lua: hook outputs, registered files, recorded copies, config values.
--   runtime  Loads the plugins again with the installed state (config values from the install pass) and records
--            which files they read. Those become the in-game virtual files (STAGING/runtime_reads.txt), and every
--            installed file goes into STAGING/exists.txt.
--   check    Loads the final in-game build (BUILD) with the in-game modloader's own io (virtual files, exists index), so
--            a missing virtual file shows up here instead of in the game. Only loadfile is mapped to BUILD.
--
-- ROOT is the folder's in-game path (Content/Scripts/Modloader); BUILD is where that build really is.
--
-- Usage: ~/.local/lua52/bin/lua tools/offline.lua install|runtime|check ROOT BUILD STAGING H1_RESOURCES

local mode, ROOT, BUILD, STAGING, H1 = arg[1], arg[2], arg[3], arg[4], arg[5]
assert( mode == "install" or mode == "runtime" or mode == "check",
	"usage: offline.lua install|runtime|check ROOT BUILD STAGING H1_RESOURCES" )
assert( ROOT and BUILD and STAGING and H1, "missing arguments" )

local realIo, realOs, realLoadfile, realPrint = io, os, loadfile, print
local CONTENT = ROOT:match( "^(.*)/Scripts/[^/]+$" )
local H1_CONTENT = H1 .. "/Content"
local started = realOs.clock()

local function normalize( path )
	path = string.gsub( path, "\\", "/" )
	path = string.gsub( path, "/+", "/" )
	path = string.gsub( path, "/%./", "/" )
	return path
end
local function under( path, prefix )
	if path == prefix then return "" end
	if string.sub( path, 1, #prefix + 1 ) == prefix .. "/" then
		return string.sub( path, #prefix + 2 )
	end
	return nil
end
local function quote( s ) return string.format( "%q", s ) end
local function shell( cmd ) assert( realOs.execute( cmd ), cmd ) end
local function fileExists( real )
	local f = realIo.open( real, "rb" )
	if f then f:close() return true end
	return false
end
local function readAll( real )
	local f = assert( realIo.open( real, "rb" ) )
	local text = f:read( "*a" )
	f:close()
	return text
end
local function writeAll( real, text )
	shell( "mkdir -p " .. quote( real:match( "^(.*)/[^/]+$" ) ) )
	local f = assert( realIo.open( real, "wb" ) )
	f:write( text )
	f:close()
end

-- Where each plugin's plugins_data files really are (not in the in-game build).
local dataSourcesChunk = realLoadfile( BUILD .. "/plugin_data_sources.lua" )
local dataSources = dataSourcesChunk and dataSourcesChunk() or {}

-- Virtual path -> real path. Writes always map into STAGING.
local links = {}      -- virtual dest -> real source, from rom.path.copy_file
local removed = {}    -- virtual paths an uninstall deleted from STAGING's view
local fakeFiles = {}  -- files the mod checks for that don't exist on Mac
fakeFiles[H1 .. "/x64/Hades.exe"] = true
local function staged( path )
	local rel = under( path, ROOT )
	if rel ~= nil then return STAGING .. "/root/" .. rel end
	rel = under( path, CONTENT )
	if rel ~= nil then return STAGING .. "/Content/" .. rel end
	return nil
end
local function readable( path )
	if removed[path] then return nil end
	if links[path] then return links[path] end
	local stage = staged( path )
	if stage and fileExists( stage ) then return stage end
	local rel = under( path, ROOT .. "/plugins_data" )
	if rel ~= nil then
		local guid, rest = rel:match( "^([^/]+)/?(.*)$" )
		if guid and dataSources[guid] then return dataSources[guid] .. "/" .. rest end
		return nil
	end
	rel = under( path, ROOT )
	if rel ~= nil then return BUILD .. "/" .. rel end
	if under( path, CONTENT ) or under( path, H1 ) then return path end
	return nil
end

-- What the runtime pass records.
local reads = {}
local readOrder = {}

local modloaderIo = {}
function modloaderIo.open( path, fmode )
	path = normalize( path )
	fmode = fmode or "r"
	if string.find( fmode, "[wa+]" ) then
		local stage = staged( path )
		if stage == nil then
			error( "write outside the modloader's folders: " .. path, 2 )
		end
		removed[path] = nil
		links[path] = nil
		shell( "mkdir -p " .. quote( stage:match( "^(.*)/[^/]+$" ) ) )
		return realIo.open( stage, fmode )
	end
	local real = readable( path )
	if real == nil then
		return nil, path .. ": No such file or directory"
	end
	local f, err = realIo.open( real, fmode )
	if f == nil then
		return nil, err
	end
	-- Opening a file only to see that it exists (the mod checks ~1,200 this way) isn't a read.
	local function record()
		if not reads[path] and not under( path, ROOT .. "/plugins" ) then
			reads[path] = real
			table.insert( readOrder, path )
		end
	end
	local handle = {}
	function handle:read( ... ) record() return f:read( ... ) end
	function handle:lines( ... ) record() return f:lines( ... ) end
	function handle:seek( ... ) return f:seek( ... ) end
	function handle:close() return f:close() end
	return handle
end
function modloaderIo.lines( path, ... )
	return assert( modloaderIo.open( path ) ):lines( ... )
end
modloaderIo.write = realIo.write
modloaderIo.read = realIo.read

-- ZJ_LPEG_SO: a native LPeg (C, built for Lua 5.2) for the install and runtime passes, in place of LuLPeg, which is
-- pure Lua and slow. It changes only the parser, not the output. The game itself always uses LuLPeg.
local nativeLpeg
local lpegSo = realOs.getenv( "ZJ_LPEG_SO" )
if lpegSo ~= nil and lpegSo ~= "" and mode ~= "check" then
	nativeLpeg = assert( package.loadlib( lpegSo, "luaopen_lpeg" ) )()
end

-- Match the game's globals (docs/history.md, stage 5), then give the modloader its io/os/loadfile through Modloader's own tables.
for _, name in ipairs( { "io", "os", "require", "package", "loadstring", "unpack", "setfenv", "getfenv", "module" } ) do
	_G[name] = nil
end
local function mappedLoadfile( path, ... )
	if type( path ) == "string" then
		local real = readable( normalize( path ) )
		if real == nil then
			return nil, "cannot open " .. path
		end
		return realLoadfile( real, ... )
	end
	return realLoadfile( path, ... )
end
loadfile = mappedLoadfile
function dofile( path ) return assert( mappedLoadfile( path ) )() end

ModloaderEmit = function( msg ) realPrint( "modloader | " .. msg ) end

-- The game's own Lua runs for real (Main.lua, RoomLogic.lua and everything they Import), so plugins see the real
-- game data. Engine natives are stubbed: every capitalised name the scripts call but never define.
-- ZJ_SCRIPTS: read the game scripts from elsewhere (e.g. vanilla copies while the mod is installed) for ZJ_PROBE runs.
local SCRIPTS = realOs.getenv( "ZJ_SCRIPTS" ) or ( CONTENT .. "/Scripts" )
local natives = {}
do
	local defined, called = {}, {}
	local p = realIo.popen( "ls " .. quote( SCRIPTS ) )
	for name in p:lines() do
		if name:match( "%.lua$" ) then
			local text = readAll( SCRIPTS .. "/" .. name )
			for fn in text:gmatch( "function%s+([%a_][%w_]*)%s*%(" ) do defined[fn] = true end
			-- Global assignments, also inside functions (GameState = {}), but not table fields (`Name = x,`).
			for line in text:gmatch( "[^\n]+" ) do
				local var, rest = line:match( "^%s*([%a_][%w_]*)%s*=([^=].*)$" )
				-- A bare `Name =` line is a table field whose value starts on the next line.
				if var and not rest:match( ",%s*$" ) and not rest:match( ",%s*%-%-.*$" ) and not rest:match( "^%s*$" ) then
					defined[var] = true
				end
			end
			for fn in ( " " .. text ):gmatch( "[^%w_%.:]([%u][%w_]*)%s*[%({\"]" ) do called[fn] = true end
			for fn in ( " " .. text ):gmatch( "[^%w_%.:]([%l_][%w_]*)%s*%(" ) do called[fn] = true end
			-- Locals, parameters and loop variables aren't natives, even when called.
			for name in text:gmatch( "local%s+([%a_][%w_]*)" ) do defined[name] = true end
			for list in text:gmatch( "function%s*[%w_%.:]*%s*%(([^%)]*)%)" ) do
				for name in list:gmatch( "[%a_][%w_]*" ) do defined[name] = true end
			end
			for list in text:gmatch( "for%s+([%w_,%s]-)%s+in%s" ) do
				for name in list:gmatch( "[%a_][%w_]*" ) do defined[name] = true end
			end
		end
	end
	p:close()
	local keywords = {}
	for word in ( "and break do else elseif end false for function goto if in local nil not or repeat return then " ..
		"true until while" ):gmatch( "%a+" ) do keywords[word] = true end
	for fn in pairs( called ) do
		-- Modloader* names are install.sh's own lines in Main.lua/RoomLogic.lua (when it's applied).
		if not defined[fn] and not keywords[fn] and _G[fn] == nil and not fn:match( "^Modloader" ) then
			natives[fn] = true
			_G[fn] = function() return nil end
		end
	end
end
-- Natives whose results the game's load-time code uses.
local nativeResults = {
	GetTime = 0,
	GetConfigOptionValue = false, -- DemoMode = false makes RunData.lua load the full game
}
for fn, result in pairs( nativeResults ) do
	_G[fn] = function() return result end
end
-- RandomLogic.lua's Rng: randomint(low, high, id), random(id), randomgaussian(id), randomseed(seed, id).
function randomint( low ) return low end
function random() return 0.5 end
function randomgaussian() return 0 end
function randomseed( _, id ) return id or 1 end
-- No time passes and no map loads here, so threads and engine callbacks never run.
function thread() end
function wait() end
function Import( name )
	return assert( realLoadfile( SCRIPTS .. "/" .. name ) )()
end

ModloaderRoot = ROOT
assert( mappedLoadfile( ROOT .. "/modloader.lua" ) )()
if nativeLpeg ~= nil then
	Modloader.preload.lpeg = function() return nativeLpeg end
	realPrint( "native LPeg " .. tostring( nativeLpeg.version() ) .. " from " .. lpegSo )
end
local S = Modloader
local rom = S.rom

-- Desktop versions of what the in-game modloader can't do.
local function useDesktopFiles()
for k in pairs( S.io ) do S.io[k] = nil end
for k, v in pairs( modloaderIo ) do S.io[k] = v end
S.os.clock = realOs.clock
S.os.time = realOs.time
S.os.date = realOs.date
S.os.getenv = function() return nil end
function S.os.remove( path )
	path = normalize( path )
	local stage = staged( path )
	if stage and fileExists( stage ) then realOs.remove( stage ) end
	links[path] = nil
	removed[path] = true
	return true
end
function S.os.rename( from, to )
	local f = S.io.open( from, "rb" )
	if not f then return nil, "no such file" end
	local text = f:read( "*a" )
	f:close()
	writeAll( assert( staged( normalize( to ) ) ), text )
	S.os.remove( from )
	return true
end
function rom.path.exists( path )
	path = normalize( path )
	if fakeFiles[path] then return true end
	local real = readable( path )
	if real == nil then return false end
	return realOs.execute( "test -e " .. quote( real ) ) == true
end
function rom.path.create_directory() return true end
function rom.path.copy_file( src, dest )
	src, dest = normalize( src ), normalize( dest )
	local real = readable( src )
	if real == nil or not fileExists( real ) then
		return false, "source not found: " .. src
	end
	if staged( dest ) == nil then
		return false, "destination outside the modloader's folders: " .. dest
	end
	links[dest] = real
	removed[dest] = nil
	return true
end
end
if mode ~= "check" then useDesktopFiles() end

-- Engine load order (docs/history.md, stage 6): Main.lua with the modloader at its top, RoomLogic.lua, then the first map.
local function runScript( name )
	local t0 = realOs.clock()
	local chunk = assert( realLoadfile( SCRIPTS .. "/" .. name ) )
	local ok, err = xpcall( chunk, debug.traceback )
	if not ok then
		S.log( "FAILED game script", name, err )
		S.failures = S.failures + 1
	end
	S.log( string.format( "ran %s (%.1fs)", name, realOs.clock() - t0 ) )
end
-- The game's Lua has a memory cap (docs/history.md, stage 7: "not enough memory" at about 250 MB peak), so track the peak.
local memPeak = 0
local function trackMemory()
	local kb = collectgarbage( "count" )
	if kb > memPeak then memPeak = kb end
end
debug.sethook( trackMemory, "", 10000 )
local function memoryReport()
	collectgarbage()
	return string.format( "Lua memory peak %.0f MB, after load %.0f MB", memPeak / 1024, collectgarbage( "count" ) / 1024 )
end
local function loadGame()
	S.Start()
	runScript( "Main.lua" )
	S.PostImport( "Main.lua" )
	S.PreImport( "RoomLogic.lua" )
	runScript( "RoomLogic.lua" )
	S.PostImport( "RoomLogic.lua" )
end

-- The order the engine reads sjson folders in matters for one thing: Zagreus' Journey finishes its install in the
-- last Animations hook. Folder order below, alphabetical inside a folder.
local folderOrder = { "Game/Text/", "Game/GUI/", "Game/Units/", "Game/Weapons/", "Game/Projectiles/", "Game/Obstacles/",
	"Game/MapGroups", "Game/Animations/" }
local function hookRank( path )
	local rel = under( path, CONTENT ) or path
	for i, prefix in ipairs( folderOrder ) do
		if string.sub( rel, 1, #prefix ) == prefix then return i end
	end
	return 0
end

-- Text entries resolve InheritFrom only against entries read before them: every vanilla and mod text file lists the
-- parent first. GodsAPI's CreateKeepsake writes a keepsake's text entries in pairs() order, which Lua 5.2 randomises
-- per process, so a "<keepsake>_Tray" entry (the rack text while equipped) can land before its parent and show no
-- name. On Windows that changes every launch; here it would be fixed at build time. Move each entry listed before its
-- parent to just after the parent; files without such entries are returned unchanged.
-- Text entries whose InheritFrom parent comes later in the file, as "child -> parent" (docs/pitfalls.md, "Text entries
-- need their InheritFrom parent listed earlier"). A text scan, so it's fast enough for every installed text file.
local function childrenBeforeParents( content )
	local ids, position = {}, {}
	for start, id in string.gmatch( content, '()%f[%w]Id%s*=%s*"([^"]+)"' ) do
		table.insert( ids, { start = start, id = id } )
		position[id] = position[id] or start
	end
	local found, last = {}, 0
	for start, parent in string.gmatch( content, '()%f[%w]InheritFrom%s*=%s*"([^"]+)"' ) do
		while ids[last + 1] and ids[last + 1].start < start do last = last + 1 end
		if position[parent] and position[parent] > start then
			table.insert( found, ( ids[last] and ids[last].id or "?" ) .. " -> " .. parent )
		end
	end
	return found
end

local function parentsFirst( content )
	if #childrenBeforeParents( content ) == 0 then return content, {} end

	local sjson = assert( rom.mods["SGG_Modding-SJSON"], "SGG_Modding-SJSON not loaded" )
	local data, _, msg = sjson.decode( content )
	if msg then error( msg ) end
	local texts = assert( data.Texts, "text file without Texts" )
	local index = {}
	for i, entry in ipairs( texts ) do
		if entry.Id and not index[entry.Id] then index[entry.Id] = i end
	end
	local moved, waiting, out = {}, {}, {}
	local function emit( entry )
		table.insert( out, entry )
		local children = entry.Id and waiting[entry.Id]
		if children then
			waiting[entry.Id] = nil
			for _, child in ipairs( children ) do emit( child ) end
		end
	end
	for i, entry in ipairs( texts ) do
		local p = entry.InheritFrom and index[entry.InheritFrom]
		if p and p > i then
			waiting[entry.InheritFrom] = waiting[entry.InheritFrom] or {}
			table.insert( waiting[entry.InheritFrom], entry )
			table.insert( moved, entry.Id or "?" )
		else
			emit( entry )
		end
	end
	assert( #out == #texts, "text reorder lost entries" )
	if #moved == 0 then return content, moved end
	for i = 1, #out do texts[i] = out[i] end
	return sjson.encode( data ), moved
end

local function serialize( value, indent )
	indent = indent or ""
	local t = type( value )
	if t == "string" then return quote( value ) end
	if t == "number" or t == "boolean" or t == "nil" then return tostring( value ) end
	assert( t == "table", "can't save a " .. t )
	local keys = {}
	for k in pairs( value ) do table.insert( keys, k ) end
	table.sort( keys, function( a, b )
		if type( a ) == type( b ) then return a < b end
		return type( a ) == "number"
	end )
	local inner = indent .. "\t"
	local parts = {}
	for _, k in ipairs( keys ) do
		local key = type( k ) == "string" and "[" .. quote( k ) .. "]" or "[" .. tostring( k ) .. "]"
		table.insert( parts, inner .. key .. " = " .. serialize( value[k], inner ) .. ",\n" )
	end
	return "{\n" .. table.concat( parts ) .. indent .. "}"
end

local function stagedFiles()
	local list = {}
	local p = realIo.popen( "cd " .. quote( STAGING ) .. " && find root Content -type f 2>/dev/null" )
	for line in p:lines() do
		local top, rest = line:match( "^([^/]+)/(.*)$" )
		table.insert( list, ( top == "root" and ROOT or CONTENT ) .. "/" .. rest )
	end
	p:close()
	return list
end

if mode == "install" then
	shell( "rm -rf " .. quote( STAGING ) .. " && mkdir -p " .. quote( STAGING ) )
	-- Settings Hell2Modding users set in the mod manager: where Hades is, and run the first-time setup.
	local overrides = realLoadfile( BUILD .. "/config_values.lua" )
	S.configValues = overrides and overrides() or {}
	loadGame()

	-- Which files each hook applies to. Hell2Modding runs a hook on every sjson file the engine reads whose full path
	-- contains the hook's path (check_path in Hell2Modding's data.cpp). So a relative path, e.g. from an uncalled
	-- rom.paths.Content (see rom.path.combine), still matches Content/<path>. Candidates: every sjson file under
	-- Content/Game, plus the absolute hook paths themselves.
	local candidates, seen = {}, {}
	local function addCandidate( path )
		if not seen[path] then seen[path] = true table.insert( candidates, path ) end
	end
	local found = realIo.popen( "cd " .. quote( CONTENT ) .. " && find Game -name '*.sjson' -type f" )
	for line in found:lines() do addCandidate( CONTENT .. "/" .. line ) end
	found:close()
	for _, entry in ipairs( S.sjsonHookOrder ) do
		if string.sub( entry.path, 1, 1 ) == "/" then addCandidate( entry.path ) end
	end
	table.sort( candidates, function( a, b )
		local ra, rb = hookRank( a ), hookRank( b )
		if ra ~= rb then return ra < rb end
		return a < b
	end )
	local matchedPath = {}
	local outputs = {}
	for _, path in ipairs( candidates ) do
		local entries = {}
		for _, entry in ipairs( S.sjsonHookOrder ) do
			if entry.path == "" or string.find( path, entry.path, 1, true ) then
				table.insert( entries, entry )
				matchedPath[entry.path] = true
			end
		end
		local real = readable( path )
		if #entries == 0 then
			-- not hooked
		elseif real == nil or not fileExists( real ) then
			S.log( "FAILED sjson hook target missing", path )
			S.failures = S.failures + 1
		else
			local content = readAll( real )
			local t0 = realOs.clock()
			local ok = true
			local keys = {}
			for _, entry in ipairs( entries ) do
				keys[entry.path] = true
				local good, result = xpcall( entry.callback, debug.traceback, entry.path, content )
				if not good then
					ok = false
					S.log( "FAILED sjson hook", path, result )
					S.failures = S.failures + 1
					break
				end
				if result ~= nil then content = result end
			end
			if ok and string.find( path, "/Game/Text/", 1, true ) then
				local moved
				content, moved = parentsFirst( content )
				if #moved > 0 then
					S.log( string.format( "text order: %s moved %d entries after their parents: %s",
						under( path, CONTENT ) or path, #moved, table.concat( moved, ", " ) ) )
				end
			end
			if ok then
				local stage = assert( staged( path ), "hooked file outside Content: " .. path )
				writeAll( stage, content )
				table.insert( outputs, path )
				local via = {}
				for key in pairs( keys ) do
					if key ~= path then table.insert( via, key ) end
				end
				table.sort( via )
				S.log( string.format( "hooked %s (%d callbacks, %.1fs)%s", under( path, CONTENT ) or path, #entries,
					realOs.clock() - t0, #via > 0 and ( " via " .. table.concat( via, ", " ) ) or "" ) )
			end
		end
	end
	-- A hook that matches no file is a hook that never fires: fail, so it gets looked at.
	local hookPaths = {}
	for _, entry in ipairs( S.sjsonHookOrder ) do hookPaths[entry.path] = true end
	for path in pairs( hookPaths ) do
		if not matchedPath[path] then
			S.log( "FAILED sjson hook matches no file", path )
			S.failures = S.failures + 1
		end
	end

	-- Where each file goes in the game's Content folder. Hell2Modding doesn't copy folders: it scans plugins_data and
	-- redirects engine opens by file name for .pkg, .pkg_manifest, .gpk, .map_text, .thing_bin, .fsb, .bik and
	-- .bik_atlas (main.cpp, ~3330-3400), and registers Hell2Modding-SJSON/X as Game/X. Placing plugins_data/<guid>/Content/X
	-- at Content/X covers a superset of that (every registered file's name is its basename; audit 2026-11-29).
	local placements, unplaced = {}, {}
	local function place( kind, src, rel )
		local old = placements[rel]
		if old ~= nil and old.src ~= src then
			S.log( "FAILED two sources for", rel, old.src, src )
			S.failures = S.failures + 1
		end
		placements[rel] = { kind = kind, src = src }
	end
	local function placeVirtual( path )
		local real = readable( path )
		local rest = under( path, ROOT .. "/plugins_data" )
		local rel = rest and ( rest:match( "^[^/]+/Content/(.+)$" ) or
			( rest:match( "^[^/]+/Hell2Modding%-SJSON/(.+)$" ) and "Game/" .. rest:match( "^[^/]+/Hell2Modding%-SJSON/(.+)$" ) ) )
		if real == nil or rel == nil then
			table.insert( unplaced, path )
		else
			place( "add", real, rel )
		end
	end
	for _, path in ipairs( outputs ) do place( "replace", staged( path ), under( path, CONTENT ) ) end
	for _, path in ipairs( S.registered.sjson ) do placeVirtual( path ) end
	for _, file in ipairs( S.registered.plugin ) do placeVirtual( file.path ) end
	for dest in pairs( links ) do placeVirtual( dest ) end
	-- Hell2Modding also registers every .sjson file in each mod's Hell2Modding-SJSON folder at startup.
	local found = realIo.popen( "cd " .. quote( STAGING .. "/root" ) .. " && find plugins_data -path '*/Hell2Modding-SJSON/*' -type f" )
	for line in found:lines() do placeVirtual( ROOT .. "/" .. line ) end
	found:close()
	for guid, source in pairs( dataSources ) do
		local p = realIo.popen( "cd " .. quote( source ) .. " && find . -type f" )
		for line in p:lines() do
			local rel = line:gsub( "^%./", "" )
			if rel:match( "^Content/" ) then
				place( "add", source .. "/" .. rel, rel:sub( 9 ) )
			elseif rel:match( "^Hell2Modding%-SJSON/" ) then
				place( "add", source .. "/" .. rel, "Game/" .. rel:sub( 20 ) )
			elseif rel:match( "^[^/]+%.pkg$" ) or rel:match( "^[^/]+%.pkg_manifest$" ) then
				-- Loaded by absolute path under Hell2Modding; Modloader's LoadPackages wrapper uses the bare name.
				place( "add", source .. "/" .. rel, "Packages/1080p/" .. rel )
				place( "add", source .. "/" .. rel, "Packages/720p/" .. rel )
			else
				table.insert( unplaced, ROOT .. "/plugins_data/" .. guid .. "/" .. rel )
			end
		end
		p:close()
	end
	local rels = {}
	for rel in pairs( placements ) do table.insert( rels, rel ) end
	table.sort( rels )
	local lines = {}
	for _, rel in ipairs( rels ) do
		table.insert( lines, placements[rel].kind .. "\t" .. placements[rel].src .. "\t" .. rel )
	end
	writeAll( STAGING .. "/placements.tsv", table.concat( lines, "\n" ) .. "\n" )
	table.sort( unplaced )
	for _, path in ipairs( unplaced ) do S.skip( "not placed in Content", path ) end

	local linkList = {}
	for dest, src in pairs( links ) do linkList[dest] = src end
	local manifest = {
		content = CONTENT,
		root = ROOT,
		hookOutputs = outputs,
		links = linkList,
		registeredSjson = S.registered.sjson,
		registeredPlugin = S.registered.plugin,
		packageOverrides = S.packageOverrides,
		audioBanks = S.audioBanks,
		failures = S.failures,
	}
	writeAll( STAGING .. "/manifest.lua", "return " .. serialize( manifest ) .. "\n" )
	writeAll( STAGING .. "/config_values.lua", "return " .. serialize( S.configSnapshot() ) .. "\n" )
	realPrint( string.format( "install pass: %d hooked files, %d copies, %d failures, %.0fs", #outputs,
		( function() local n = 0 for _ in pairs( links ) do n = n + 1 end return n end )(), S.failures,
		realOs.clock() - started ) )
elseif mode == "check" then
	loadGame()
	-- The game's load only: the checks below read every installed text file, which would inflate the peak.
	local loadMemory = memoryReport()
	-- ZJ_PROBE=<file.lua>: run a snippet against the loaded game data (TraitData, ScreenData, …) for debugging.
	local probe = realOs.getenv( "ZJ_PROBE" )
	if probe ~= nil and probe ~= "" then
		local chunk = assert( realLoadfile( probe ) )
		local ok, err = xpcall( chunk, debug.traceback, realPrint )
		if not ok then realPrint( "probe failed: " .. tostring( err ) ) end
	end
	-- Every keepsake the rack shows, and every displayed trait a plugin adds, must have its text and icon installed.
	-- The engine shows a missing text as its raw Id and a missing icon as a blank slot, with no log line
	-- (docs/pitfalls.md, "Build checks"). The installed view: vanilla files, with placements.tsv's replacements and additions.
	local installed = {}
	local p = realIo.popen( "cd " .. quote( CONTENT ) .. " && find Game/Text Game/Animations -name '*.sjson' -type f" )
	for rel in p:lines() do installed[rel] = CONTENT .. "/" .. rel end
	p:close()
	for line in realIo.lines( STAGING .. "/placements.tsv" ) do
		local _, src, rel = line:match( "^([^\t]+)\t([^\t]+)\t([^\t]+)$" )
		if rel and ( rel:match( "^Game/Text/" ) or rel:match( "^Game/Animations/" ) ) and rel:match( "%.sjson$" ) then
			installed[rel] = src
		end
	end
	-- Every installed text file, all languages: a child entry before its parent shows a blank name (keepsake names).
	local orderFiles, orderProblems = 0, 0
	for rel, real in pairs( installed ) do
		if rel:match( "^Game/Text/" ) then
			orderFiles = orderFiles + 1
			for _, problem in ipairs( childrenBeforeParents( readAll( real ) ) ) do
				S.log( "FAILED text entry before its InheritFrom parent:", rel, problem )
				orderProblems = orderProblems + 1
			end
		end
	end
	S.failures = S.failures + orderProblems
	S.log( string.format( "text order: %d installed text files checked, %d entries before their parent", orderFiles, orderProblems ) )
	-- Text presence is checked in English only.
	local texts, anims = {}, {}
	for rel, real in pairs( installed ) do
		local into = rel:match( "^Game/Text/en/" ) and texts or rel:match( "^Game/Animations/" ) and anims or nil
		if into ~= nil then
			local key = into == texts and "Id" or "Name"
			local text = readAll( real )
			for id in text:gmatch( "[%s{]" .. key .. "%s*=%s*\"([^\"]+)\"" ) do into[id] = true end
			for id in text:gmatch( "[%s{]" .. key .. "%s*=%s*([%w_%-%.]+)" ) do into[id] = true end
		end
	end
	local missing = {}
	local function need( set, id, what )
		if type( id ) == "string" and not set[id] then
			table.insert( missing, what .. " " .. id )
		end
	end
	local checked = {}
	local function checkTrait( name )
		local trait = TraitData and TraitData[name]
		if trait == nil or checked[name] then return end
		checked[name] = true
		need( texts, trait.Name or name, "text" )
		need( texts, trait.CustomTrayText, "text" )
		need( anims, trait.Icon, "icon" )
		for _, signoff in ipairs( trait.SignOffData or {} ) do need( texts, signoff.Text, "text" ) end
	end
	local rack = ScreenData and ScreenData.KeepsakeRack and ScreenData.KeepsakeRack.ItemOrder or {}
	for _, name in ipairs( rack ) do checkTrait( name ) end
	for name, trait in pairs( TraitData or {} ) do
		for _, guid in ipairs( rom.mods.loading_order ) do
			if string.sub( name, 1, #guid + 1 ) == guid .. "-" and trait.Icon ~= nil then checkTrait( name ) end
		end
	end
	for _, gift in pairs( GiftData or {} ) do
		local first = type( gift ) == "table" and gift[1]
		if type( first ) == "table" and checked[first.Gift] then
			need( anims, gift.MaxedIcon, "icon" )
			need( anims, gift.MaxedSticker, "icon" )
		end
	end
	table.sort( missing )
	for _, what in ipairs( missing ) do
		S.log( "FAILED missing in installed files:", what )
		S.failures = S.failures + 1
	end
	S.log( string.format( "keepsake/trait assets: %d traits checked (%d in the keepsake rack), %d missing", ( function()
		local n = 0 for _ in pairs( checked ) do n = n + 1 end return n end )(), #rack, #missing ) )
	local zj = rom.mods["NikkelM-Zagreus_Journey"]
	realPrint( string.format( "check pass: %d failures, Zagreus' Journey installation valid: %s, %s, %.0fs", S.failures,
		tostring( zj and zj.IsValidInstallation ), loadMemory, realOs.clock() - started ) )
	if not ( zj and zj.IsValidInstallation ) then S.failures = S.failures + 1 end
else
	local manifest = assert( realLoadfile( STAGING .. "/manifest.lua" ) )()
	for dest, src in pairs( manifest.links ) do links[dest] = src end
	S.configValues = assert( realLoadfile( STAGING .. "/config_values.lua" ) )()
	-- Save every sjson decode for Modloader's decode cache (in-game LuLPeg runs out of memory).
	local function longString( text )
		local level = 0
		while string.find( text, "]" .. string.rep( "=", level ) .. "]", 1, true ) do level = level + 1 end
		local eq = string.rep( "=", level )
		return "[" .. eq .. "[\n" .. text .. "]" .. eq .. "]"
	end
	local function number( n )
		if n ~= n then return "(0/0)" end
		if n == math.huge then return "(1/0)" end
		if n == -math.huge then return "(-1/0)" end
		if math.floor( n ) == n and math.abs( n ) < 2^53 then return string.format( "%d", n ) end
		return string.format( "%.17g", n )
	end
	local function value( v, out )
		local t = type( v )
		if t == "string" then out[#out + 1] = quote( v )
		elseif t == "number" then out[#out + 1] = number( v )
		elseif t == "boolean" then out[#out + 1] = tostring( v )
		elseif t == "table" then
			local meta = getmetatable( v )
			if meta and meta.__sjsontype == "array" then
				out[#out + 1] = "A{"
				for i = 1, #v do value( v[i], out ) out[#out + 1] = "," end
				out[#out + 1] = "}"
			else
				out[#out + 1] = "O({"
				for k, x in pairs( v ) do
					out[#out + 1] = "["
					value( k, out )
					out[#out + 1] = "]="
					value( x, out )
					out[#out + 1] = ","
				end
				out[#out + 1] = "},{"
				for _, k in ipairs( meta and meta.__sjsonorder or {} ) do
					value( k, out )
					out[#out + 1] = ","
				end
				out[#out + 1] = "})"
			end
		else
			error( "can't save a decoded " .. t )
		end
	end
	local decodedIndex, decodedCount = {}, 0
	S.recordDecode = function( text, result )
		if type( result ) ~= "table" then return end
		local key = S.stripCR( text )
		local name = string.format( "%04d.lua", decodedCount )
		decodedCount = decodedCount + 1
		local out = { "local O, A = ...\nreturn { text = ", longString( key ), ", value = " }
		value( result, out )
		out[#out + 1] = " }\n"
		writeAll( STAGING .. "/decoded/" .. name, table.concat( out ) )
		decodedIndex[#key] = decodedIndex[#key] or {}
		table.insert( decodedIndex[#key], name )
	end
	loadGame()
	S.recordDecode = nil
	writeAll( STAGING .. "/decoded_index.lua", "return " .. serialize( decodedIndex ) .. "\n" )

	-- rom.data.load_package_overrides_set as the mod leaves it with a valid install, for enginepatch's native
	-- LoadPackage hook (enginepatch/package_overrides.c): one line per package, then the packages to load in its place.
	local overrideLines = {}
	for name, list in pairs( S.packageOverrides ) do
		table.insert( overrideLines, name .. "\t" .. table.concat( list, "\t" ) )
	end
	table.sort( overrideLines )
	writeAll( STAGING .. "/package_overrides.tsv", table.concat( overrideLines, "\n" ) .. "\n" )

	local out = {}
	for _, path in ipairs( readOrder ) do
		table.insert( out, path .. "\t" .. reads[path] )
	end
	writeAll( STAGING .. "/runtime_reads.txt", table.concat( out, "\n" ) .. "\n" )
	local exists = stagedFiles()
	for dest in pairs( links ) do table.insert( exists, dest ) end
	for path in pairs( fakeFiles ) do table.insert( exists, path ) end
	for guid, source in pairs( dataSources ) do
		local p = realIo.popen( "cd " .. quote( source ) .. " && find . -type f" )
		for line in p:lines() do
			table.insert( exists, ROOT .. "/plugins_data/" .. guid .. "/" .. line:gsub( "^%./", "" ) )
		end
		p:close()
	end
	table.sort( exists )
	writeAll( STAGING .. "/exists.txt", table.concat( exists, "\n" ) .. "\n" )
	realPrint( string.format( "runtime pass: %d files read, %d sjson decodes saved, %d existing files, %d failures, %.0fs",
		#readOrder, decodedCount, #exists, S.failures, realOs.clock() - started ) )
end

-- Skips (Modloader's S.skip: stubs, dropped writes, unplaced files) need a reason in tools/build_allowlist.lua.
do
	local TOOLS = ( arg[0]:match( "^(.*)/[^/]+$" ) or "." )
	local allowlist = assert( realLoadfile( TOOLS .. "/build_allowlist.lua" ) )()
	local unexplained = 0
	for _, key in ipairs( S.skipOrder ) do
		local explained = false
		for _, rule in ipairs( allowlist ) do
			if string.find( key, rule.match ) then explained = true break end
		end
		if not explained then
			S.log( "FAILED unexplained skip (add it to tools/build_allowlist.lua with a reason, or fix it):", key )
			unexplained = unexplained + 1
		end
	end
	S.failures = S.failures + unexplained
	realPrint( string.format( "%s pass: %d skips, %d unexplained", mode, #S.skipOrder, unexplained ) )
end
if S.failures > 0 then realOs.exit( 1 ) end
