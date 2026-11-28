
-- MacPortSpike stage 3: start a run in Hades 1's A_Combat01, fight Erebus enemies, leave through its exit door.
-- Remove with ~/code/hades/mac-port-spike/stage3.sh revert

-- Writes msg into Hades II.log. Release builds stub out DebugPrint, so ask the engine to load a
-- package that doesn't exist; it logs "Loading package: MacPortSpikeLog_<msg>.pkg".
function MacPortSpikeLog( msg )
	local safe = string.gsub( msg, "[^%w%-]", "_" )
	LoadPackages({ Name = "MacPortSpikeLog_" .. safe, IgnoreAssert = true })
end

-- Hades II's generated Erebus encounter. StartRoom calls LoadSpawnPackages on the encounter right after the map
-- loads, which also loads encounterData.LoadPackages: run rooms have no room-level LoadPackages field.
EncounterData.MacPortSpikeTartarusEncounter =
{
	InheritFrom = { "GeneratedF" },
	LoadPackages =
	{
		-- Erebus enemy art. F_* maps get it from their MapGroup; A_* maps get the Tartarus group instead (run 1).
		"BiomeF",
		"ModsNikkelMHadesBiomesFxOriginal",
		"NikkelM-HadesBiomesFxModded",
		"RoomManagerModsNikkelMHadesBiomes",
		"ModsNikkelMHadesBiomesDevOriginal",
	},
}

-- In RoomSetData.F (so SetupRunData sets RoomSetName = "F") but not in RoomSets.F, so vanilla runs never pick it.
-- SetupRunData resolves InheritFrom again at every StartNewRun.
RoomSetData.F.A_Combat01 =
{
	InheritFrom = { "BaseF_Combat" },
	LegalEncounters = { "MacPortSpikeTartarusEncounter" },
	IneligibleRewards = { "Devotion" },
	EntranceDirection = "Right",
	NumExits = 1,
	ZoomFraction = 0.95,
	FlipHorizontalChance = 0.0,
	-- ChooseNextRoomData takes LinkedRoom as-is, skipping eligibility checks: a known vanilla Erebus room.
	LinkedRoom = "F_Combat01",
}
RoomData.A_Combat01 = RoomSetData.F.A_Combat01
RoomData.A_Combat01.Name = "A_Combat01"
RoomData.A_Combat01.RoomSetName = "F"
EncounterData.MacPortSpikeTartarusEncounter.Name = "MacPortSpikeTartarusEncounter"
ProcessDataInheritance( EncounterData.MacPortSpikeTartarusEncounter, EncounterData )
ProcessDataInheritance( RoomData.A_Combat01, RoomData )

-- Walking out of the Training Grounds calls UseEscapeDoor -> StartOver. Start the run in A_Combat01 instead of
-- an F_Opening room. Bounties (Chaos trials) and explicit starting rooms are left alone.
MacPortSpikeBaseStartOver = MacPortSpikeBaseStartOver or StartOver
function StartOver( args )
	args = args or {}
	if args.ActiveBounty == nil and args.StartingRoomName == nil then
		args.StartingRoomName = "A_Combat01"
		MacPortSpikeLog( "StartOver_to_A_Combat01" )
	end
	return MacPortSpikeBaseStartOver( args )
end

OnAnyLoad
{
	function( triggerArgs )
		local mapName = triggerArgs.name
		if mapName == "A_Combat01" then
			local room = CurrentRun.CurrentRoom
			MacPortSpikeLog( "loaded_A_Combat01 encounter=" .. tostring( room.Encounter and room.Encounter.Name )
				.. " reward=" .. tostring( room.ChosenRewardType ) .. " set=" .. tostring( room.RoomSetName ) )
			thread( function()
				wait( 4.0 )
				local doors = GetIdsByType({ Name = "TartarusDoor03b" })
				MacPortSpikeLog( "in_A_Combat01 enemies=" .. TableLength( ActiveEnemies )
					.. " doors=" .. #doors .. " exitGroup=" .. #GetIds({ Name = "ExitDoors" }) )
			end )
		elseif CurrentRun ~= nil and CurrentRun.CurrentRoom ~= nil and CurrentRun.RoomHistory ~= nil then
			local prev = CurrentRun.RoomHistory[#CurrentRun.RoomHistory]
			if prev ~= nil and prev.Name == "A_Combat01" then
				MacPortSpikeLog( "left_A_Combat01_into_" .. mapName )
			end
		end
	end
}
