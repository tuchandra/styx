
-- MacPortSpike stage 1. Remove with ~/code/hades/mac-port-spike/stage1.sh revert

-- Writes msg into Hades II.log. Release builds stub out DebugPrint, so we also ask the engine
-- to load a package that doesn't exist; it logs "Error opening file: .../MacPortSpikeLog_<msg>.pkg_manifest".
function MacPortSpikeLog( msg )
	DebugPrint({ Text = "MacPortSpike: " .. msg })
	local safe = string.gsub( msg, "[^%w%-]", "_" )
	LoadPackages({ Name = "MacPortSpikeLog_" .. safe, IgnoreAssert = true })
end

OnAnyLoad
{
	function( triggerArgs )
		local mapName = triggerArgs.name
		if mapName ~= "Hub_Main" and mapName ~= "Hub_PreRun" then
			return
		end
		thread( function()
			wait( 2.0 )
			MacPortSpikeLog( "map=" .. tostring( mapName ) )
			LoadPackages({ Name = "TartarusModsNikkelMHadesBiomes" })
			local heroId = CurrentRun.Hero.ObjectId
			local controlId = SpawnObstacle({ Name = "MacPortSpikeControlStatue", DestinationId = heroId, OffsetX = -500, OffsetY = -400, Group = "Standing" })
			local furyId = SpawnObstacle({ Name = "MacPortSpikeFuryStatue", DestinationId = heroId, OffsetX = 500, OffsetY = -400, Group = "Standing" })
			-- A second Fury statue far to the right. Two identical copies means the mod-only texture renders.
			local furyId2 = SpawnObstacle({ Name = "MacPortSpikeFuryStatue", DestinationId = heroId, OffsetX = 1100, OffsetY = 200, Group = "Standing" })
			SetScale({ Id = controlId, Fraction = 0.25 })
			SetScale({ Id = furyId, Fraction = 0.25 })
			SetScale({ Id = furyId2, Fraction = 0.25 })
			MacPortSpikeLog( "spawned control=" .. tostring( controlId ) .. " fury=" .. tostring( furyId ) .. " fury2=" .. tostring( furyId2 ) )
		end )
	end
}
