
-- MacPortSpike stage 4: a run in Hades 1's A_Combat01 against Hades 1 Wretched Thugs (HeavyMelee).
-- Remove with ~/code/hades/mac-port-spike/stage4.sh revert

-- Writes msg into Hades II.log. Release builds stub out DebugPrint, so ask the engine to load a
-- package that doesn't exist; it logs "Loading package: MacPortSpikeLog_<msg>.pkg".
function MacPortSpikeLog( msg )
	local safe = string.gsub( msg, "[^%w%-]", "_" )
	LoadPackages({ Name = "MacPortSpikeLog_" .. safe, IgnoreAssert = true })
end

-- Wretched Thug, hand-converted from Hades 1's EnemyData (the mod's HadesEnemyData.lua) the way the mod's
-- EnemyData.lua does it. Unit/animation sjson comes from stage4/build.py; art is Hades 1 Bink videos in Movies/.
local macPortSpikeThugBinks =
{
	"EnemyWretchThugAttack_Bink",
	"EnemyWretchThugDeathVFX_Bink",
	"EnemyWretchThugIdle_Bink",
	"EnemyWretchThugOnHit_Bink",
	"EnemyWretchThugStart_Bink",
	"EnemyWretchThugWalk_Bink",
}

EnemyData.HeavyMelee =
{
	InheritFrom = { "BaseVulnerableEnemy" },
	GenusName = "HeavyMelee",
	Material = "Bone",
	MaxHealth = 160,
	HealthBarOffsetY = -230,
	HitSparkOffsetZ = 175,
	PreferredSpawnPoint = "EnemyPointMelee",
	Groups = { "GroundEnemies" },
	LargeUnitCap = 3,
	IsAggroedSound = "/SFX/Enemy Sounds/HeavyMelee/EmoteAlerted",
	Binks = macPortSpikeThugBinks,

	-- Hades 1 kept these in Enemies.sjson (Life/Thing); Hades II reads them from Lua.
	DeathAnimation = "EnemyWretchThugDeath",
	DeathFx = "EnemyDeathFx",
	DeathSound = "/SFX/Enemy Sounds/HeavyMelee/EmoteDying",
	InvulnerableFx = "Invincibubble",
	ActivateFx = "EnemySummonRune",
	ActivateAnimation = "EnemyActivationFadeInWretchThugContainer",
	StunAnimations = { Default = "EnemyWretchThugOnHit" },

	-- From the mod's BaseVulnerableEnemy replacement: Hades 1 activation look, no Hades II spawn fx.
	ActivateFx2 = "nil",
	ActivateFxPreSpawn = "nil",
	ActivateFadeIn = false,
	ActivateTint = false,
	ActivateStartAlpha = 1.0,
	DefaultAIData =
	{
		DeepInheritance = true,
		MoveWithinRange = true,
		StopMoveWithinRange = false,
		PreAttackStop = true,
		PreAttackEndStop = true,
		PostAttackStop = false,
		PreAttackAngleTowardTarget = true,
		WaitForAngleTowardTarget = true,
		DontRetreatIfCharmed = false,
		AttackDistanceBuffer = 0,
		MoveSuccessDistance = 125,
		SkipSelfVelocityIfImpactSlow = false,
	},

	AIOptions = { "AggroAI" },
	WeaponOptions = { "HeavyMelee" },
	GeneratorData = { DifficultyRating = 10 },
}

-- Hades 1's WeaponData.HeavyMelee.AIData with keys renamed for Hades II (the mod's WeaponData.lua), plus values
-- Hades 1 kept on the sjson weapon (SelfVelocity, FireFx, Projectile).
WeaponData.HeavyMelee =
{
	StartingWeapon = false,
	AIData =
	{
		DeepInheritance = true,
		ProjectileName = "HeavyMelee",
		FireSelfVelocity = 1000.0,
		FireFx = "EnemyHeavySlash",
		BarrelLength = 0,
		NumProjectiles = 1,

		TrackTargetDuringCharge = false,
		AngleTowardsTargetWhileFiring = false,
		PreAttackSound = "/SFX/Enemy Sounds/HeavyMelee/EmoteCharging",
		PreAttackAnimation = "EnemyWretchThugAttackCharge",
		PreAttackDuration = 0.4,
		PreFireAnimation = "EnemyWretchThugAttackCharge",
		PreFireDuration = 0.13,
		FireAnimation = "EnemyWretchThugAttackFire",
		FireDuration = 0.9,
		PostAttackAnimation = "EnemyWretchThugIdle",
		PostAttackDuration = 1.5,
		PreAttackCancelSound = "/Leftovers/SFX/ImpRef02_GoDown",
		PreAttackEndShake = true,
		PreAttackEndShakeSound = "/Leftovers/SFX/SprintChargeUp",
		AttackDistance = 200,
		RetreatBufferDistance = 150,
	},
	Sounds =
	{
		FireSounds = { { Name = "/SFX/Enemy Sounds/HeavyMelee/EmoteAttacking" } },
	},
}

-- One wave of three Thugs at the map's melee spawn points. StartRoom calls LoadSpawnPackages on the encounter right
-- after the map loads, which loads encounterData.LoadPackages: run rooms have no room-level LoadPackages field.
EncounterData.MacPortSpikeThugEncounter =
{
	UnthreadedEvents = EncounterSets.EncounterEventsDefault,
	-- Required: the spawn loop calls RandomFloat( SpawnIntervalMin, SpawnIntervalMax ) (run 1 crashed without them).
	-- Generated encounters inherit them; hand-written ones like FIntroFight set them per wave in OverrideValues.
	SpawnIntervalMin = 0.2,
	SpawnIntervalMax = 0.4,
	SpawnWaves =
	{
		{
			Spawns =
			{
				{ Name = "HeavyMelee", CountMin = 3, CountMax = 3 },
			},
			StartDelay = 1,
		},
	},
	LoadPackages =
	{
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
	LegalEncounters = { "MacPortSpikeThugEncounter" },
	IneligibleRewards = { "Devotion" },
	EntranceDirection = "Right",
	NumExits = 1,
	ZoomFraction = 0.95,
	FlipHorizontalChance = 0.0,
	-- StartRoomPreLoadBinks preloads room.Binks.
	Binks = macPortSpikeThugBinks,
	-- ChooseNextRoomData takes LinkedRoom as-is, skipping eligibility checks: a known vanilla Erebus room.
	LinkedRoom = "F_Combat01",
}
RoomData.A_Combat01 = RoomSetData.F.A_Combat01
RoomData.A_Combat01.Name = "A_Combat01"
RoomData.A_Combat01.RoomSetName = "F"
EncounterData.MacPortSpikeThugEncounter.Name = "MacPortSpikeThugEncounter"
EnemyData.HeavyMelee.Name = "HeavyMelee"
WeaponData.HeavyMelee.Name = "HeavyMelee"
ProcessDataInheritance( EnemyData.HeavyMelee, EnemyData )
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
				.. " reward=" .. tostring( room.ChosenRewardType ) )
			thread( function()
				wait( 4.0 )
				MacPortSpikeLog( "in_A_Combat01 enemies=" .. TableLength( ActiveEnemies )
					.. " thugs=" .. #GetIdsByType({ Name = "HeavyMelee" }) )
			end )
		elseif CurrentRun ~= nil and CurrentRun.CurrentRoom ~= nil and CurrentRun.RoomHistory ~= nil then
			local prev = CurrentRun.RoomHistory[#CurrentRun.RoomHistory]
			if prev ~= nil and prev.Name == "A_Combat01" then
				MacPortSpikeLog( "left_A_Combat01_into_" .. mapName )
			end
		end
	end
}
