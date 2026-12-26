// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "CatCursor",
    platforms: [
        .macOS(.v14)
    ],
    products: [
        .library(
            name: "CatCursorCore",
            targets: ["CatCursorCore"]
        ),
        .executable(
            name: "CatCursor",
            targets: ["CatCursor"]
        )
    ],
    dependencies: [
        .package(path: "../Shared")
    ],
    targets: [
        .target(
            name: "CatCursorCore",
            path: "Sources/CatCursorCore"
        ),
        .executableTarget(
            name: "CatCursor",
            dependencies: [
                "CatCursorCore",
                .product(name: "CatCursorAssets", package: "Shared")
            ],
            path: "Sources/CatCursor"
        ),
        .testTarget(
            name: "CatCursorTests",
            dependencies: ["CatCursorCore"],
            path: "Tests/CatCursorTests"
        )
    ]
)
