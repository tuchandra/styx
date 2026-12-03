-- Debug switches (docs/settings-and-debugging.md): test tools driven by debug.lua next to the launcher's settings.lua.
-- Off unless that file exists. Loaded by modloader.lua with its Modloader table; the wrappers are installed from
-- Modloader.PostImport( "RoomLogic.lua" ):
--   startRoom, heroHealth, heroMana: the StartNewRun wrapper (S.wrapStartNewRun)
--   outlineEnemies, flashEnemies: the SetupUnit wrapper (S.wrapSetupUnit)
--   explainItems: the OpenGhostAdminScreen wrapper (S.wrapGhostAdmin)

local S = ...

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
