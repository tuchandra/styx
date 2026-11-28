
-- MacPortSpike stage 2: walk into Hades 1's A_Combat01 as a hub-style room.
-- Remove with ~/code/hades/mac-port-spike/stage2.sh revert

-- Writes msg into Hades II.log. Release builds stub out DebugPrint, so ask the engine to load a
-- package that doesn't exist; it logs "Loading package: MacPortSpikeLog_<msg>.pkg".
function MacPortSpikeLog( msg )
	local safe = string.gsub( msg, "[^%w%-]", "_" )
	LoadPackages({ Name = "MacPortSpikeLog_" .. safe, IgnoreAssert = true })
end


-- Defined flat (no InheritFrom): RunData.lua already resolved inheritance before this file's tail runs.
HubRoomData.A_Combat01 =
{
	Name = "A_Combat01",
	ObjectiveStartX = 40,
	SaveProfileLocationText = "Location_Home",
	ZoomFraction = 0.95,
	-- Without this, StartRoomPresentation runs and crashes on the missing Encounter, leaving input blocked.
	EntranceFunctionName = "EnterHubRoomPresentation",
	-- A map gets only its first matching MapGroup (Tartarus). DeathAreaRoomTransition loads these after the map,
	-- standing in for the mod's native load_package_overrides_set.
	LoadPackages =
	{
		"ModsNikkelMHadesBiomesFxOriginal",
		"NikkelM-HadesBiomesFxModded",
		"RoomManagerModsNikkelMHadesBiomes",
		"ModsNikkelMHadesBiomesDevOriginal",
	},
}

MacPortSpikeEntered = false

OnAnyLoad
{
	function( triggerArgs )
		local mapName = triggerArgs.name
		if mapName == "Hub_PreRun" and not MacPortSpikeEntered then
			MacPortSpikeEntered = true
			thread( function()
				wait( 3.0 )
				MacPortSpikeLog( "leaving " .. mapName )
				-- Packages loaded here are unloaded on map change; MapGroups entries (stage2.sh) should load them instead.
				CurrentRun.Hero.ObjectId = nil
				LoadMap({ Name = "A_Combat01" })
			end )
		elseif mapName == "A_Combat01" then
			thread( function()
				wait( 3.0 )
				local heroes = GetIdsByType({ Name = "_PlayerUnit" })
				local bricks = GetIdsByType({ Name = "TartarusTerrainBrick22a" })
				local candles = GetIdsByType({ Name = "TartarusCandles01b" })
				MacPortSpikeLog( "in A_Combat01 heroes=" .. #heroes .. " heroId=" .. tostring( CurrentRun.Hero.ObjectId )
					.. " bricks22a=" .. #bricks .. " candles01b=" .. #candles )
			end )
		end
	end
}
