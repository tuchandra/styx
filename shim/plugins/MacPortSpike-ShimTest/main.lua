-- MacPortSpike stage 6 test plugin. Same setup as Zagreus' Journey's main.lua (src/main.lua), then a ModUtil wrap
-- that sends new runs from the Training Grounds straight to a vanilla Erebus room.
import = require
local mods = rom.mods
mods["SGG_Modding-ENVY"].auto()
rom = rom
_PLUGIN = _PLUGIN
game = rom.game
import_as_fallback( game )
modutil = mods["SGG_Modding-ModUtil"]
chalk = mods["SGG_Modding-Chalk"]
reload = mods["SGG_Modding-ReLoad"]

config = chalk.auto( "config.lua" )
public.config = config

local log = rom.log.info
log( "ShimTest main.lua", "envy_import=" .. type( import ), "config.startRoom=" .. tostring( config.startRoom ) )

local function on_ready()
	if config.enabled == false then return end
	log( "ShimTest on_ready", "StartOver=" .. type( game.StartOver ), "RoomData=" .. type( game.RoomData ) )
	modutil.mod.Path.Wrap( "StartOver", function( base, args )
		args = args or {}
		if args.ActiveBounty == nil and args.StartingRoomName == nil then
			args.StartingRoomName = config.startRoom
			log( "ShimTest StartOver to", config.startRoom )
		end
		return base( args )
	end )
end

local loader = reload.auto_single()
modutil.once_loaded.game( function()
	loader.load( on_ready )
end )
mods.on_all_mods_loaded( function()
	modutil.once_loaded.game( function()
		log( "ShimTest late load ran" )
	end )
end )
