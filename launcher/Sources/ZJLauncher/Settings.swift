import Foundation

/// A Zagreus' Journey setting from its config.lua, as Modloader keys it ("section|key" in NikkelM-Zagreus_Journey.cfg).
struct ModOption: Identifiable {
    let key: String
    let title: String
    let detail: String
    var id: String { key }
}

struct OptionGroup: Identifiable {
    let title: String
    let note: String?
    let options: [ModOption]
    var id: String { title }
}

enum ModOptions {
    static let configFile = "NikkelM-Zagreus_Journey.cfg"

    // Descriptions condensed from the mod's config.lua. The debugging section and the fresh-file speedrun option
    // are left out (the first is install plumbing; the second can break a real save's progression).
    static let groups: [OptionGroup] = [
        OptionGroup(title: "Gameplay", note: nil, options: [
            ModOption(key: "config.gameplay|z_ExcludeFromDreamDives", title: "Keep out of Dream Dives",
                      detail: "Tartarus, Asphodel, Elysium and Styx won't appear in Dream Dives."),
        ]),
        OptionGroup(title: "Accessibility", note: nil, options: [
            ModOption(key: "config.accessibility|z_GoddessMode", title: "Goddess Mode",
                      detail: "Drops the mod's enemy health and armour scaling (30–45% less health, 10–20% less armour)."),
            ModOption(key: "config.accessibility|z_FadeToBlackEnteringHades", title: "Fade to black before Hades",
                      detail: "Leaving the Temple of Styx fades to black instead of white."),
        ]),
        OptionGroup(title: "Speedrunning", note: nil, options: [
            ModOption(key: "config.speedrunning|z_SpeedrunForceTwoSack", title: "Two-sack Styx",
                      detail: "The Satyr Sack always spawns in the second Styx wing you visit."),
            ModOption(key: "config.speedrunning|z_SpeedrunSkipOpeningThanatos", title: "Skip opening Thanatos",
                      detail: "The first room's reward spawns at once, so Thanatos' dialogue can be skipped."),
            ModOption(key: "config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableLongMinibossEncounters",
                      title: "No long minibosses", detail: "None of the three minibosses below appear."),
            ModOption(key: "config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableBargeOfDeath",
                      title: "No Barge of Death", detail: "Asphodel."),
            ModOption(key: "config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableAsterius",
                      title: "No Asterius miniboss", detail: "Elysium."),
            ModOption(key: "config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableTinyVermin",
                      title: "No Tiny Vermin", detail: "Styx."),
        ]),
        OptionGroup(title: "Cheats", note: "These change your save for good: turning them off later doesn't undo them.", options: [
            ModOption(key: "config.cheats|z_UnlockGameplayIncantations", title: "Unlock incantations",
                      detail: "Every non-story incantation the mod adds. Not reversible."),
            ModOption(key: "config.cheats|z_UnlockAllCosmetics", title: "Unlock cosmetics",
                      detail: "Every cosmetic and Arcana card-back pack the mod adds. Not reversible."),
            ModOption(key: "config.cheats|z_UnlockAllKeepsakesAndCompanions", title: "Unlock keepsakes and companions",
                      detail: "Unlocks them now and ranks companions to 5 (the rank stays if you turn this off)."),
        ]),
    ]
}

enum Region: String, CaseIterable, Identifiable, Codable {
    case tartarus = "Tartarus", asphodel = "Asphodel", elysium = "Elysium", styx = "Styx"
    var id: String { rawValue }
}

/// The launcher's own state (settings.json) and the Lua file generated from it for Modloader (settings.lua).
struct LauncherSettings: Codable, Equatable {
    var startRegion: Region = .tartarus
    /// Only options switched on; anything absent keeps the mod's default (off).
    var enabled: Set<String> = []

    static func load(_ paths: Paths) -> LauncherSettings {
        let url = paths.settingsDir.appending(path: "settings.json")
        guard let data = try? Data(contentsOf: url),
              let settings = try? JSONDecoder().decode(LauncherSettings.self, from: data) else { return LauncherSettings() }
        return settings
    }

    func save(_ paths: Paths) throws {
        try FileManager.default.createDirectory(at: paths.settingsDir, withIntermediateDirectories: true)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try encoder.encode(self).write(to: paths.settingsDir.appending(path: "settings.json"), options: .atomic)
        try lua.write(to: paths.settingsDir.appending(path: "settings.lua"), atomically: true, encoding: .utf8)
    }

    /// Every listed option is written (true or false), so turning one off here also overrides an install-time value.
    var lua: String {
        var lines = ["-- Written by the Zagreus' Journey launcher (launcher/). Read by Modloader (modloader/modloader.lua).",
                     "return {",
                     "\tstartRegion = \"\(startRegion.rawValue)\",",
                     "\tconfig = {",
                     "\t\t[\"\(ModOptions.configFile)\"] = {"]
        for group in ModOptions.groups {
            for option in group.options {
                lines.append("\t\t\t[\"\(option.key)\"] = \(enabled.contains(option.key)),")
            }
        }
        lines += ["\t\t},", "\t},", "}", ""]
        return lines.joined(separator: "\n")
    }
}
