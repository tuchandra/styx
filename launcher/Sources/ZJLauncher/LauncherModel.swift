import Foundation
import SwiftUI

@MainActor
final class LauncherModel: ObservableObject {
    @Published var status = Status()
    @Published var settings = LauncherSettings()
    @Published var log: [String] = []
    @Published var busy: String?
    @Published var error: String?
    let paths: Paths?

    init() {
        do {
            paths = try Paths.find()
        } catch {
            paths = nil
            self.error = error.localizedDescription
            return
        }
        settings = LauncherSettings.load(paths!)
        status = Status.check(paths!)
        // Make sure settings.lua matches what the window shows, even before the first change.
        save()
    }

    var canPlay: Bool { busy == nil && status.gameFound && status.installed && !status.running }
    var canChangeInstall: Bool { busy == nil && status.gameFound && !status.running }

    func refresh() {
        guard let paths else { return }
        let now = Status.check(paths)
        if now != status { status = now }
    }

    func setRegion(_ region: Region) {
        settings.startRegion = region
        save()
    }

    func setOption(_ key: String, _ on: Bool) {
        if on { settings.enabled.insert(key) } else { settings.enabled.remove(key) }
        save()
    }

    private func save() {
        guard let paths else { return }
        do { try settings.save(paths) } catch { self.error = "Couldn't save settings: \(error.localizedDescription)" }
    }

    func play() {
        guard let paths else { return }
        perform("Starting Hades II…") { model in
            let backup = try SaveBackup.make(paths)
            model.append("Saves backed up to \(backup.lastPathComponent)")
            try await model.script("play.sh")
            model.append("Pick PLAY → your profile in the game.")
        }
    }

    func closeGame() {
        perform("Closing Hades II…") { model in
            try await model.script("tools/probe_launch.sh", ["quit"])
        }
    }

    /// Build if there's no build yet (about 3.5 minutes), then apply.
    func install() {
        let needsBuild = !status.built
        perform("Installing…") { model in
            if needsBuild { try await model.script("install.sh", ["build"]) }
            try await model.script("install.sh", ["apply"])
        }
    }

    /// Revert, rebuild and apply: picks up changes to the mod, its dependencies or MacShim. The game isn't launched
    /// in between, so the run checkpoint doesn't matter here (unlike a plain Remove).
    func reinstall() {
        let installed = status.installed
        perform("Rebuilding (about 3.5 minutes)…") { model in
            if installed { try await model.script("install.sh", ["revert"]) }
            try await model.script("install.sh", ["build"])
            try await model.script("install.sh", ["apply"])
        }
    }

    func remove() {
        perform("Removing…") { model in
            try await model.script("install.sh", ["revert"])
        }
    }

    func append(_ line: String) {
        log.append(line)
        if log.count > 400 { log.removeFirst(log.count - 400) }
    }

    private func script(_ name: String, _ arguments: [String] = []) async throws {
        guard let paths else { return }
        append("$ \(([name] + arguments).joined(separator: " "))")
        let status = try await Shell.run(name, arguments, in: paths.repo) { line in
            Task { @MainActor in self.append(line) }
        }
        if status != 0 { throw LauncherError("\(name) \(arguments.joined(separator: " ")) failed (exit \(status)). See the log.") }
    }

    private func perform(_ label: String, _ work: @escaping (LauncherModel) async throws -> Void) {
        busy = label
        error = nil
        Task {
            do {
                try await work(self)
            } catch {
                self.error = error.localizedDescription
            }
            busy = nil
            refresh()
        }
    }
}
