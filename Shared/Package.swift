// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "CatCursorAssets",
    products: [
        .library(name: "CatCursorAssets", targets: ["CatCursorAssets"])
    ],
    targets: [
        .target(
            name: "CatCursorAssets",
            path: ".",
            sources: ["CatSounds.swift"],
            resources: [.copy("Sounds")]
        )
    ]
)
