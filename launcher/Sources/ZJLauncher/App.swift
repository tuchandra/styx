import SwiftUI

@main
struct ZJLauncherApp: App {
    var body: some Scene {
        Window("Zagreus' Journey", id: "main") {
            ContentView().frame(minWidth: 720, idealWidth: 820, maxWidth: 1100, minHeight: 640, idealHeight: 760)
        }
        .windowResizability(.contentSize)
        .defaultSize(width: 820, height: 760)
        .commands { CommandGroup(replacing: .newItem) {} }
    }
}
