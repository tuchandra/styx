
-- MacPortSpike stage 5 probe: which standard Lua libraries does vanilla Mac Hades II's Lua expose?
-- ENVY/ModUtil (the mod's dependencies) need debug.*, setfenv/getfenv, load and io.
-- Remove with ~/code/hades/mac-port-spike/stage5.sh revert

function MacPortSpikeLog( msg )
	local safe = string.gsub( msg, "[^%w%-]", "_" )
	LoadPackages({ Name = "MacPortSpikeLog_" .. safe, IgnoreAssert = true })
end

local function macPortSpikeLookup( path )
	local value = _G
	for part in string.gmatch( path, "[^%.]+" ) do
		if type( value ) ~= "table" then
			return nil
		end
		value = rawget( value, part )
	end
	return value
end

-- Short codes keep each log line under the file name length limit: f=function t=table n=nil.
local macPortSpikeProbeGroups =
{
	{ "_G.Import", "require", "load", "loadstring", "loadfile", "dofile", "setfenv", "getfenv", "module", "unpack", "rawlen" },
	{ "debug", "debug.getinfo", "debug.getupvalue", "debug.setupvalue", "debug.upvaluejoin", "debug.upvalueid",
		"debug.getlocal", "debug.setlocal", "debug.sethook", "debug.gethook", "debug.getregistry", "debug.getmetatable", "debug.traceback" },
	{ "io", "io.open", "io.lines", "io.output", "io.stdout", "os", "os.clock", "os.time", "os.remove", "os.getenv", "os.rename" },
	{ "package", "package.path", "package.loaded", "package.searchers", "coroutine", "coroutine.running", "string.dump", "bit32", "utf8", "jit", "table.unpack", "table.pack" },
}

local function macPortSpikeRunProbe()
	MacPortSpikeLog( "probe_version_" .. tostring( _VERSION ) )
	for i, group in ipairs( macPortSpikeProbeGroups ) do
		local parts = {}
		for _, path in ipairs( group ) do
			local kind = type( macPortSpikeLookup( path ) )
			table.insert( parts, string.gsub( path, "%.", "-" ) .. "=" .. string.sub( kind, 1, 1 ) )
		end
		MacPortSpikeLog( "probe" .. i .. "_" .. table.concat( parts, "_" ) )
	end

	-- Do they work, not just exist?
	local ok, result = pcall( function()
		local chunk = load( "return 41 + 1", "probe", "t", { } )
		return chunk()
	end )
	MacPortSpikeLog( "probe_load_env_ok=" .. tostring( ok ) .. "_result=" .. tostring( result ) )

	ok, result = pcall( function()
		local f = io.open( "/etc/hosts", "r" )
		local line = f:read( "*l" )
		f:close()
		return #line
	end )
	MacPortSpikeLog( "probe_io_read_ok=" .. tostring( ok ) )

	ok, result = pcall( function()
		local captured = 7
		local function inner() return captured end
		local name, value = debug.getupvalue( inner, 1 )
		return name .. "_" .. tostring( value )
	end )
	MacPortSpikeLog( "probe_getupvalue_ok=" .. tostring( ok ) .. "_" .. tostring( result ) )

	if package ~= nil and type( package.path ) == "string" then
		MacPortSpikeLog( "probe_package_path_len=" .. #package.path )
	end
end

MacPortSpikeProbeDone = false
OnAnyLoad
{
	function( triggerArgs )
		if not MacPortSpikeProbeDone then
			MacPortSpikeProbeDone = true
			macPortSpikeRunProbe()
		end
	end
}
