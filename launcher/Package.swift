// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "ZJLauncher",
    platforms: [.macOS(.v14)],
    targets: [
        .executableTarget(name: "ZJLauncher"),
    ]
)
