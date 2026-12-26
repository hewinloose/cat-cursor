import Foundation

public enum CatSounds {
    public static func url(for name: String) -> URL? {
        func lookup(in bundle: Bundle) -> URL? {
            bundle.url(forResource: name, withExtension: "mp3", subdirectory: "Sounds")
        }
        // Packaged apps contain Sounds directly; only SwiftPM builds need the module bundle.
        return lookup(in: .main) ?? lookup(in: .module)
    }
}
