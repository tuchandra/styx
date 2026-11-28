import SwiftUI

@main
struct ZJLauncherApp: App {
    var body: some Scene {
        Window("Zagreus' Journey", id: "main") {
            ContentView().frame(minWidth: 440, idealWidth: 460, maxWidth: 560, minHeight: 640, idealHeight: 760)
        }
        .windowResizability(.contentSize)
        .defaultSize(width: 460, height: 760)
        .commands { CommandGroup(replacing: .newItem) {} }
    }
}
