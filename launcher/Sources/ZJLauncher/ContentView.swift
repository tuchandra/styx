import SwiftUI

enum Theme {
    static let gold = Color(red: 0.86, green: 0.72, blue: 0.38)
    static let goldDim = Color(red: 0.62, green: 0.54, blue: 0.32)
    static let green = Color(red: 0.42, green: 0.78, blue: 0.52)
    static let ember = Color(red: 0.86, green: 0.32, blue: 0.28)
    static let top = Color(red: 0.16, green: 0.05, blue: 0.06)
    static let ink = Color(red: 0.05, green: 0.03, blue: 0.04)
    static let card = Color(red: 0.14, green: 0.08, blue: 0.09)
}

struct ContentView: View {
    @StateObject private var model = LauncherModel()
    @State private var confirmRemove = false
    @State private var confirmClose = false
    @State private var settingsTab = ModOptions.sections[0].title
    private let timer = Timer.publish(every: 2, on: .main, in: .common).autoconnect()

    var body: some View {
        ZStack {
            LinearGradient(colors: [Theme.top, Theme.ink], startPoint: .top, endPoint: .bottom).ignoresSafeArea()
            VStack(alignment: .leading, spacing: 14) {
                header
                statusRow
                if let error = model.error {
                    Text(error).font(.caption).foregroundStyle(Theme.ember).fixedSize(horizontal: false, vertical: true)
                }
                playButtons
                ScrollView {
                    VStack(alignment: .leading, spacing: 14) {
                        optionsCards
                        installCard
                    }
                }
                logBox
            }
            .padding(20)
        }
        .preferredColorScheme(.dark)
        .onReceive(timer) { _ in model.refresh() }
        .alert("Remove the mod?", isPresented: $confirmRemove) {
            Button("Cancel", role: .cancel) {}
            Button("Remove", role: .destructive) { model.remove() }
        } message: {
            Text("Puts the game's files back. First make sure no profile's run is paused inside a Zagreus' Journey room: leave the run (or use Undo Night) before removing, or that profile won't load.")
        }
        .alert("Close Hades II?", isPresented: $confirmClose) {
            Button("Cancel", role: .cancel) {}
            Button("Close", role: .destructive) { model.closeGame() }
        } message: {
            Text("Like quitting from the Dock. Quitting from the game's own menu is gentler; use this if it's stuck.")
        }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text("HADES II · MAC").font(.system(size: 11, weight: .semibold, design: .serif)).tracking(3)
                .foregroundStyle(Theme.goldDim)
            Text("Zagreus' Journey").font(.system(size: 28, weight: .medium, design: .serif)).foregroundStyle(Theme.gold)
        }
    }

    private var statusRow: some View {
        HStack(spacing: 8) {
            Chip(ok: model.status.gameFound, on: "Game found", off: "Game missing")
            Chip(ok: model.status.installed, on: "Mod installed", off: "Mod not installed")
            Chip(ok: model.status.running ? true : nil, on: "Running", off: "Not running")
        }
    }

    private var playButtons: some View {
        HStack(spacing: 8) {
            Button(action: { model.play() }) {
                Text(model.busy ?? "Play").frame(maxWidth: .infinity)
            }
            .buttonStyle(FilledButton())
            .disabled(!model.canPlay)
            if model.status.running {
                Button("Close game") { confirmClose = true }
                    .buttonStyle(OutlineButton(color: Theme.ember))
                    .disabled(model.busy != nil)
                    .frame(width: 120)
            }
        }
    }

    /// One tab per mod; within a tab, the setting groups in two columns.
    private var optionsCards: some View {
        VStack(alignment: .leading, spacing: 10) {
            Picker("Settings", selection: $settingsTab) {
                ForEach(ModOptions.sections) { section in Text(section.title).tag(section.title) }
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            ForEach(ModOptions.sections.filter { $0.title == settingsTab }) { section in
                Card(title: "\(section.title) settings", note: [section.note, model.status.running
                     ? "The game reads these when it starts: changes apply next launch."
                     : "The settings the mod shows in Hell2Modding's menu. Read when the game starts."]
                     .compactMap { $0 }.joined(separator: " ")) {
                    LazyVGrid(columns: [GridItem(.flexible(), spacing: 18, alignment: .top),
                                        GridItem(.flexible(), spacing: 18, alignment: .top)],
                              alignment: .leading, spacing: 14) {
                        ForEach(section.groups) { group in
                            VStack(alignment: .leading, spacing: 6) {
                                Text(group.title.uppercased()).font(.caption2.weight(.semibold)).tracking(1.5)
                                    .foregroundStyle(Theme.goldDim)
                                if let note = group.note {
                                    Text(note).font(.caption2).foregroundStyle(Theme.ember)
                                        .fixedSize(horizontal: false, vertical: true)
                                }
                                ForEach(group.options) { option in optionRow(option) }
                            }
                        }
                    }
                }
            }
        }
    }

    @ViewBuilder
    private func optionRow(_ option: ModOption) -> some View {
        let label = VStack(alignment: .leading, spacing: 1) {
            Text(option.title).font(.callout)
            if !option.detail.isEmpty {
                Text(option.detail).font(.caption).foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        switch option.kind {
        case .toggle:
            Toggle(isOn: Binding(get: { model.settings.isOn(option) }, set: { model.setToggle(option, $0) })) { label }
                .toggleStyle(.switch)
                .tint(Theme.green)
        case let .number(_, range, step, unit):
            HStack {
                label
                Text("\(model.settings.number(option))\(unit)").font(.callout.monospacedDigit()).foregroundStyle(Theme.gold)
                Stepper("", value: Binding(get: { model.settings.number(option) }, set: { model.setNumber(option, $0) }),
                        in: range, step: step)
                    .labelsHidden()
            }
        }
    }

    private var installCard: some View {
        Card(title: "Install", note: "Each runs the repo's install.sh. The game has to be closed. Building takes under a minute (about 10 seconds when only Modloader changed); installing and removing take seconds.") {
            HStack(spacing: 8) {
                if model.status.installed {
                    Button("Rebuild and reinstall", action: { model.reinstall() }).buttonStyle(OutlineButton(color: Theme.gold))
                    Button("Remove") { confirmRemove = true }.buttonStyle(OutlineButton(color: Theme.ember))
                } else {
                    Button(model.status.built ? "Install" : "Build and install", action: { model.install() })
                        .buttonStyle(OutlineButton(color: Theme.gold))
                }
            }
            .disabled(!model.canChangeInstall)
        }
    }

    private var logBox: some View {
        ScrollViewReader { proxy in
            ScrollView {
                LazyVStack(alignment: .leading, spacing: 1) {
                    if model.log.isEmpty {
                        Text("Script output appears here.")
                    }
                    ForEach(Array(model.log.enumerated()), id: \.offset) { index, line in
                        Text(line).id(index)
                    }
                }
                .font(.system(size: 10, design: .monospaced))
                .foregroundStyle(Theme.goldDim)
                .textSelection(.enabled)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .frame(height: 90)
            .padding(8)
            .background(Theme.ink.opacity(0.8), in: RoundedRectangle(cornerRadius: 8))
            .onChange(of: model.log.count) { _, count in proxy.scrollTo(count - 1, anchor: .bottom) }
        }
    }
}

struct Card<Content: View>: View {
    let title: String
    let note: String?
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(title).font(.system(size: 15, weight: .semibold, design: .serif)).foregroundStyle(Theme.gold)
            content
            if let note {
                Text(note).font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
        }
        .padding(12)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(Theme.card.opacity(0.92), in: RoundedRectangle(cornerRadius: 12))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(Theme.gold.opacity(0.2)))
    }
}

struct Chip: View {
    let ok: Bool?
    let on: String
    let off: String

    var body: some View {
        HStack(spacing: 6) {
            Circle().fill(ok == true ? Theme.green : ok == false ? Theme.ember : Theme.goldDim).frame(width: 7, height: 7)
            Text(ok == true ? on : off).font(.caption.weight(.medium)).foregroundStyle(.white.opacity(0.8))
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 5)
        .background(Theme.card, in: Capsule())
    }
}

struct FilledButton: ButtonStyle {
    @Environment(\.isEnabled) private var isEnabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 15, weight: .semibold, design: .serif))
            .padding(.vertical, 11)
            .foregroundStyle(Theme.ink)
            .background(Theme.gold.opacity(isEnabled ? (configuration.isPressed ? 0.75 : 1) : 0.35),
                        in: RoundedRectangle(cornerRadius: 10))
    }
}

struct OutlineButton: ButtonStyle {
    let color: Color
    @Environment(\.isEnabled) private var isEnabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 13, weight: .semibold, design: .serif))
            .padding(.vertical, 9)
            .padding(.horizontal, 12)
            .frame(maxWidth: .infinity)
            .foregroundStyle(color)
            .background(Theme.card, in: RoundedRectangle(cornerRadius: 10))
            .overlay(RoundedRectangle(cornerRadius: 10).stroke(color.opacity(0.45)))
            .opacity(isEnabled ? (configuration.isPressed ? 0.75 : 1) : 0.4)
    }
}
