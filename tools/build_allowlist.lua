-- Skips the offline passes accept (tools/offline.lua). A skip is something Modloader or the build does differently from
-- Hell2Modding: a stubbed rom.* function, a dropped file write, a plugin file not placed in Content. Every skip a pass
-- hits must match a rule here, so each difference has a stated reason that someone can check. Say what makes the
-- reason true (code, file:line) or mark it "unverified". `match` is a Lua pattern searched in "<kind> <detail>".
return {
	-- Settings
	{ match = "^io write dropped .*/config/[^/]+%.cfg$",
		reason = "Plugin config lives in memory (config_values.lua plus the launcher's settings.lua); Hell2Modding writes " ..
			"the .cfg only on install/uninstall or from the ImGui menu (docs/pitfalls.md, Saves audit)." },
	{ match = "^io write dropped .*/plugins_data/NikkelM%-Zagreus_Journey/cache/hiddenConfig%.sjson$",
		reason = "Install/uninstall results only; install.sh build marks the success screen shown (docs/pitfalls.md, Saves)." },
	{ match = "^stub config file save$",
		reason = "Chalk saves after binding (Chalk main.lua:270) and Zagreus' Journey prunes orphaned keys " ..
			"(src/main.lua:121-128); neither changes a value. Config lives in memory on Mac." },
	{ match = "^stub config file reload$",
		reason = "Only the orphan prune above (src/main.lua:127), which reloads from an emptied file to drop old keys." },
	{ match = "^stub os%.clock$",
		reason = "No os in game; Modloader's clock rises 1 ms per call. Callers: ZJ's load timing (src/main.lua:139-604) " ..
			"and a retry wait in FirstTimeSetup.lua:29-30, which needs it to rise." },
	{ match = "^stub rom%.path%.create_directory$",
		reason = "Only before a file write, which is dropped (SJSON encode_file, SJSON main.lua:83) or a debug dump " ..
			"(DemonDaemon main.lua:65). The offline passes create folders as they write." },
	{ match = "^path not found .*/Hades/.*/Content/modimporter%.log%.txt$",
		reason = "Zagreus' Journey checks for Hades 1 mods (src/Scripts/Meta/Utils.lua:565); absent when none are installed." },
	-- Files placed another way
	{ match = "^not placed in Content .*/plugins_data/NikkelM%-Hades_OST_for_the_Music_Maker/Audio/[^/]+%.bank$",
		reason = "install.sh places the OST banks in Audio/Desktop; rom.audio.load_bank loads them by name." },
	{ match = "^not placed in Content .*/plugins_data/NikkelM%-Hades_OST_for_the_Music_Maker/Audio/GUIDs%.txt$",
		reason = "No Lua in the mod or its dependencies reads GUIDs.txt (grep, 2026-11-29)." },
	{ match = "^not placed in Content .*/plugins_data/NikkelM%-Zagreus_Journey/cache/sjsonLoads%.sjson$",
		reason = "A cache file the mod reads with io; install.sh serves every cache file through the vfs." },
	-- Features replaced or missing
	{ match = "^stub rom%.gui%.",
		reason = "Hell2Modding's ImGui overlay; the launcher app sets the mod's settings instead (docs/settings-and-debugging.md)." },
	{ match = "^stub rom%.tethers%.[a-z_]+$",
		reason = "Offline only: in the game, enginepatch provides rom.tethers (EnginepatchTethers, set after " ..
			"luaL_openlibs); the offline passes have no engine to move things." },
}
