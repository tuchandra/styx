import Foundation

/// Paths and status checks. The launcher does nothing itself that the repo's scripts don't already do: it runs
/// play.sh, install.sh and tools/probe_launch.sh, and writes the settings file MacShim reads.
struct Paths {
    let repo: URL
    let home = FileManager.default.homeDirectoryForCurrentUser

    var gameApp: URL { home.appending(path: "Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app") }
    var executable: URL { gameApp.appending(path: "Contents/MacOS/Hades II") }
    var saves: URL { home.appending(path: "Library/Application Support/Supergiant Games/Hades II") }
    var gameLog: URL { saves.appending(path: "Hades II.log") }
    var backups: URL { repo.deletingLastPathComponent().appending(path: "save-backups") }
    /// Must match SETTINGS in install.sh.
    var settingsDir: URL { home.appending(path: "Library/Application Support/ZagreusJourneyMac") }
    var installState: URL { repo.appending(path: "install/state") }
    var installBuild: URL { repo.appending(path: "install/build/MacShim/plugins.lua") }

    /// The repo holding play.sh and install.sh: ZJ_REPO, or the first folder above the app that has them.
    static func find() throws -> Paths {
        let fm = FileManager.default
        func isRepo(_ url: URL) -> Bool {
            fm.fileExists(atPath: url.appending(path: "play.sh").path)
                && fm.fileExists(atPath: url.appending(path: "install.sh").path)
        }
        if let env = ProcessInfo.processInfo.environment["ZJ_REPO"], !env.isEmpty {
            let url = URL(filePath: env, directoryHint: .isDirectory)
            if isRepo(url) { return Paths(repo: url) }
        }
        var current = Bundle.main.bundleURL.standardizedFileURL
        for _ in 0..<8 {
            if isRepo(current) { return Paths(repo: current) }
            current.deleteLastPathComponent()
        }
        throw LauncherError("Can't find the mac-port-spike repo (play.sh, install.sh). Keep the app inside it, or set ZJ_REPO.")
    }
}

struct Status: Equatable {
    var gameFound = false
    var installed = false
    var built = false
    var running = false

    static func check(_ paths: Paths) -> Status {
        let fm = FileManager.default
        return Status(
            gameFound: fm.isExecutableFile(atPath: paths.executable.path),
            installed: fm.fileExists(atPath: paths.installState.path),
            built: fm.fileExists(atPath: paths.installBuild.path),
            running: gameRunning()
        )
    }

    static func gameRunning() -> Bool {
        let process = Process()
        process.executableURL = URL(filePath: "/usr/bin/pgrep")
        process.arguments = ["-x", "Hades II"]
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        guard (try? process.run()) != nil else { return false }
        process.waitUntilExit()
        return process.terminationStatus == 0
    }
}

struct LauncherError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

enum Shell {
    /// GUI apps start with a minimal PATH; the scripts need uv (install.sh) and the Xcode tools (build_probe.sh).
    static var environment: [String: String] {
        var env = ProcessInfo.processInfo.environment
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        let extra = ["\(home)/.local/bin", "/opt/homebrew/bin", "/usr/local/bin"]
        env["PATH"] = (extra + [env["PATH"] ?? "/usr/bin:/bin:/usr/sbin:/sbin"]).joined(separator: ":")
        return env
    }

    /// Runs a repo script with bash, passing each output line to `output`. Returns the exit status.
    static func run(_ script: String, _ arguments: [String] = [], in repo: URL,
                    output: @escaping @Sendable (String) -> Void) async throws -> Int32 {
        let process = Process()
        process.executableURL = URL(filePath: "/bin/bash")
        process.arguments = [repo.appending(path: script).path] + arguments
        process.currentDirectoryURL = repo
        process.environment = environment
        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe
        // play.sh leaves the game running with this pipe as its parent's output; the game itself writes to a log
        // file (probe_launch.sh), so reading stops at bash's exit rather than the game's.
        let lines = LineBuffer(output)
        pipe.fileHandleForReading.readabilityHandler = { handle in
            let data = handle.availableData
            if data.isEmpty {
                handle.readabilityHandler = nil
            } else {
                lines.append(data)
            }
        }
        return try await withCheckedThrowingContinuation { continuation in
            process.terminationHandler = { finished in
                pipe.fileHandleForReading.readabilityHandler = nil
                if let rest = try? pipe.fileHandleForReading.readToEnd() { lines.append(rest) }
                lines.flush()
                continuation.resume(returning: finished.terminationStatus)
            }
            do {
                try process.run()
            } catch {
                process.terminationHandler = nil
                continuation.resume(throwing: error)
            }
        }
    }
}

/// Splits streamed bytes into lines.
final class LineBuffer: @unchecked Sendable {
    private var pending = Data()
    private let lock = NSLock()
    private let output: @Sendable (String) -> Void

    init(_ output: @escaping @Sendable (String) -> Void) { self.output = output }

    func append(_ data: Data) {
        lock.lock()
        defer { lock.unlock() }
        pending.append(data)
        while let newline = pending.firstIndex(of: UInt8(ascii: "\n")) {
            let line = pending[pending.startIndex..<newline]
            pending.removeSubrange(pending.startIndex...newline)
            output(String(decoding: line, as: UTF8.self))
        }
    }

    func flush() {
        lock.lock()
        defer { lock.unlock() }
        if !pending.isEmpty {
            output(String(decoding: pending, as: UTF8.self))
            pending.removeAll()
        }
    }
}

enum SaveBackup {
    static let suffix = "-launcher"
    static let keep = 20

    /// Copies the saves folder to save-backups/hades2-<timestamp>-launcher (the repo rule before loading modded
    /// content), then deletes the oldest launcher-made copies beyond `keep`. Other backups are never touched.
    static func make(_ paths: Paths) throws -> URL {
        let fm = FileManager.default
        let formatter = DateFormatter()
        formatter.dateFormat = "yyyyMMdd-HHmmss"
        let folder = paths.backups.appending(path: "hades2-\(formatter.string(from: .now))\(suffix)")
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        try fm.copyItem(at: paths.saves, to: folder.appending(path: paths.saves.lastPathComponent))
        let ours = try fm.contentsOfDirectory(atPath: paths.backups.path)
            .filter { $0.hasPrefix("hades2-") && $0.hasSuffix(suffix) }
            .sorted()
        for name in ours.dropLast(keep) {
            try fm.removeItem(at: paths.backups.appending(path: name))
        }
        return folder
    }
}
