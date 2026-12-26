import Foundation

public enum CatSounds {
    public static func url(for name: String) -> URL? {
        Bundle.module.url(forResource: name, withExtension: "mp3", subdirectory: "Sounds")
    }
}
