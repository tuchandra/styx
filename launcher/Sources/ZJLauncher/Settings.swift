import Foundation

/// How a setting is shown and what it holds. Defaults are the mod's own (its config.lua).
enum OptionKind {
    case toggle(default: Bool)
    case number(default: Int, range: ClosedRange<Int>, step: Int, unit: String)
}

/// A mod setting from its config.lua, as Modloader keys it: "section|key" in the mod's "<guid>.cfg".
struct ModOption: Identifiable {
    let file: String
    let key: String
    let title: String
    let detail: String
    let kind: OptionKind
    var id: String { "\(file)::\(key)" }
}

struct OptionGroup: Identifiable {
    let title: String
    let note: String?
    let options: [ModOption]
    var id: String { title }
}

/// One mod's settings, shown as one card.
struct ModSection: Identifiable {
    let title: String
    let note: String?
    let groups: [OptionGroup]
    var id: String { title }
    var options: [ModOption] { groups.flatMap(\.options) }
}

enum ModOptions {
    static let zagreusJourney = "NikkelM-Zagreus_Journey.cfg"
    static let dreamDiveTweaks = "zerp-DreamDiveTweaks.cfg"

    private static func zj(_ key: String, _ title: String, _ detail: String) -> ModOption {
        ModOption(file: zagreusJourney, key: key, title: title, detail: detail, kind: .toggle(default: false))
    }

    private static func ddt(_ key: String, _ title: String, _ detail: String, on: Bool) -> ModOption {
        ModOption(file: dreamDiveTweaks, key: key, title: title, detail: detail, kind: .toggle(default: on))
    }

    private static func ddt(_ key: String, _ title: String, _ detail: String, number: Int, _ range: ClosedRange<Int>,
                            step: Int = 1, unit: String = "") -> ModOption {
        ModOption(file: dreamDiveTweaks, key: key, title: title, detail: detail,
                  kind: .number(default: number, range: range, step: step, unit: unit))
    }

    static let sections: [ModSection] = [
        // Descriptions condensed from the mod's config.lua. The debugging section and the fresh-file speedrun option
        // are left out (the first is install plumbing; the second can break a real save's progression).
        ModSection(title: "Zagreus' Journey", note: nil, groups: [
            OptionGroup(title: "Gameplay", note: nil, options: [
                zj("config.gameplay|z_ExcludeFromDreamDives", "Keep out of Dream Dives",
                   "Tartarus, Asphodel, Elysium and Styx won't appear in Dream Dives. Dream Dive Tweaks then allows at most 8 regions."),
            ]),
            OptionGroup(title: "Accessibility", note: nil, options: [
                zj("config.accessibility|z_GoddessMode", "Goddess Mode",
                   "Drops the mod's enemy health and armour scaling (30–45% less health, 10–20% less armour)."),
                zj("config.accessibility|z_FadeToBlackEnteringHades", "Fade to black before Hades",
                   "Leaving the Temple of Styx fades to black instead of white."),
            ]),
            OptionGroup(title: "Speedrunning", note: nil, options: [
                zj("config.speedrunning|z_SpeedrunForceTwoSack", "Two-sack Styx",
                   "The Satyr Sack always spawns in the second Styx wing you visit."),
                zj("config.speedrunning|z_SpeedrunSkipOpeningThanatos", "Skip opening Thanatos",
                   "The first room's reward spawns at once, so Thanatos' dialogue can be skipped."),
                zj("config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableLongMinibossEncounters",
                   "No long minibosses", "None of the three minibosses below appear."),
                zj("config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableBargeOfDeath",
                   "No Barge of Death", "Asphodel."),
                zj("config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableAsterius",
                   "No Asterius miniboss", "Elysium."),
                zj("config.speedrunning.z_LongMinibossEncounters|z_SpeedrunDisableTinyVermin",
                   "No Tiny Vermin", "Styx."),
            ]),
            OptionGroup(title: "Cheats", note: "These change your save for good: turning them off later doesn't undo them.", options: [
                zj("config.cheats|z_UnlockGameplayIncantations", "Unlock incantations",
                   "Every non-story incantation the mod adds. Not reversible."),
                zj("config.cheats|z_UnlockAllCosmetics", "Unlock cosmetics",
                   "Every cosmetic and Arcana card-back pack the mod adds. Not reversible."),
                zj("config.cheats|z_UnlockAllKeepsakesAndCompanions", "Unlock keepsakes and companions",
                   "Unlocks them now and ranks companions to 5 (the rank stays if you turn this off)."),
            ]),
        ]),
        // From the mod's config.lua and its in-game menu (imgui.lua), with the menu's ranges. Left at their defaults:
        // the custom region order and the endless-mode scaling (past 12 regions).
        ModSection(title: "Dream Dive Tweaks", note: "Biome pool settings take effect on the next run from the Crossroads.", groups: [
            OptionGroup(title: "Dream Dive length", note: nil, options: [
                ddt("config|enabled", "Dream Dive Tweaks on", "Off turns every tweak below off.", on: true),
                ddt("config|biome_count", "Regions", "Up to 12 with Zagreus' Journey's regions, otherwise up to 8.",
                    number: 4, 2...12),
            ]),
            OptionGroup(title: "Biome pool", note: nil, options: [
                ddt("config.biome_pool|disable_zag_biomes", "No Zagreus' Journey regions",
                    "Leave Tartarus, Asphodel, Elysium and Styx out of Dream Dives (then at most 8 regions).", on: false),
                ddt("config.biome_pool|deterministic_biome_order", "Deterministic region order",
                    "Undo Night keeps the current region order.", on: false),
                ddt("config.biome_pool|larger_starting_pool", "Larger starting pool",
                    "Erebus, Ephyra and Tartarus can be the first region.", on: false),
                ddt("config.biome_pool|easy_first_biome", "Easy first region",
                    "Never Tartarus, the Summit, Elysium, Styx or Olympus first.", on: false),
                ddt("config.biome_pool|hard_last_biome", "Hard final region",
                    "Always one of Tartarus, the Summit, Elysium, Styx or Olympus last.", on: false),
            ]),
            OptionGroup(title: "Gameplay tweaks", note: nil, options: [
                ddt("config.biome_pool|dodge_softcap", "Dodge softcaps", "Softcaps for Hasty Retreat and Wispy Wiles.", on: true),
                ddt("config|increase_scorch_cap", "Scorch cap 9999", "Raise the Scorch cap to 9999.", on: true),
                ddt("config|morrigan_dmg_boost", "Boost Blood Triad",
                    "Global damage bonuses also boost Blood Triad, from the region below.", on: true),
                ddt("config|morrigan_dmg_boost_start", "Blood Triad boost from region", "", number: 5, 5...12),
                ddt("config|late_biome_start", "Late-region scaling from region",
                    "Extra enemy scaling, compounding from this region on.", number: 5, 5...12),
                ddt("config|late_biome_damage_ramp", "Late-region damage ramp", "100% adds nothing.",
                    number: 100, 90...115, unit: "%"),
                ddt("config|late_biome_health_ramp", "Late-region health ramp", "100% adds nothing.",
                    number: 100, 90...115, unit: "%"),
                ddt("config|max_gods_increase_interval", "More gods every … regions",
                    "The first increase is always after 4 regions.", number: 4, 1...6),
                ddt("config|hammer_hermes_interval", "More hammers and Hermes every … regions",
                    "The first increase is always after 4 regions.", number: 4, 1...6),
            ]),
            OptionGroup(title: "Misc tweaks", note: nil, options: [
                ddt("config.disable_visage_forms|model", "No Visage Form models", "Disable Visage Form textures and models.", on: true),
                ddt("config.disable_visage_forms|voice", "No Visage Form voice", "Disable Visage Form voice modulation.", on: true),
                ddt("config|dream_resources", "Resources in Dream Dives", "Harvestable resources can spawn.", on: true),
                ddt("config|early_unlock", "Unlock Dream Dives early",
                    "Needs Chronos and Typhon each fought at least once.", on: false),
                ddt("config|shop_music_fix", "Shop music fix", "Shops in Dream Dives get their music.", on: true),
                ddt("config|meta_reward_fix", "Meta reward fix", "Final regions don't get too many meta rewards.", on: true),
                ddt("config|meta_reward_fix_chance_cap", "Meta reward chance cap", "With the fix above.",
                    number: 50, 30...90, step: 5, unit: "%"),
                ddt("config|hermes_shrine_chance", "Hermes Shrine chance",
                    "Chance of a Hermes Shrine instead of a Well Shop after a boss.", number: 50, 0...100, step: 5, unit: "%"),
                ddt("config|purging_well", "Purging wells after bosses", "Alongside Charon's well.", on: true),
            ]),
        ]),
    ]

    static var all: [ModOption] { sections.flatMap(\.options) }
}

/// The launcher's own state (settings.json) and the Lua file generated from it for Modloader (settings.lua).
/// Only values that differ from the mod's default need storing, but every listed option is written to settings.lua.
struct LauncherSettings: Codable, Equatable {
    var toggles: [String: Bool] = [:]
    var numbers: [String: Int] = [:]

    init() {}

    private enum CodingKeys: String, CodingKey { case toggles, numbers, enabled }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        toggles = try c.decodeIfPresent([String: Bool].self, forKey: .toggles) ?? [:]
        numbers = try c.decodeIfPresent([String: Int].self, forKey: .numbers) ?? [:]
        // Before Dream Dive Tweaks: "enabled", the Zagreus' Journey keys switched on.
        for key in try c.decodeIfPresent(Set<String>.self, forKey: .enabled) ?? [] {
            toggles["\(ModOptions.zagreusJourney)::\(key)"] = true
        }
    }

    func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(toggles, forKey: .toggles)
        try c.encode(numbers, forKey: .numbers)
    }

    func isOn(_ option: ModOption) -> Bool {
        guard case let .toggle(dflt) = option.kind else { return false }
        return toggles[option.id] ?? dflt
    }

    func number(_ option: ModOption) -> Int {
        guard case let .number(dflt, range, _, _) = option.kind else { return 0 }
        return min(max(numbers[option.id] ?? dflt, range.lowerBound), range.upperBound)
    }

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

    /// Every listed option is written, so a value set here also overrides an install-time one.
    var lua: String {
        var lines = ["-- Written by the Zagreus' Journey launcher (launcher/). Read by Modloader (modloader/modloader.lua).",
                     "return {",
                     "\tconfig = {"]
        for file in [ModOptions.zagreusJourney, ModOptions.dreamDiveTweaks] {
            lines.append("\t\t[\"\(file)\"] = {")
            for option in ModOptions.all where option.file == file {
                let value: String
                switch option.kind {
                case .toggle: value = String(isOn(option))
                case .number: value = String(number(option))
                }
                lines.append("\t\t\t[\"\(option.key)\"] = \(value),")
            }
            lines.append("\t\t},")
        }
        lines += ["\t},", "}", ""]
        return lines.joined(separator: "\n")
    }
}
