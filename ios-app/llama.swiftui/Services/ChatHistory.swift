import Foundation

/// Persists the chat transcript to the app's Documents directory as JSON.
/// One file, one conversation: mirrors this app's single chat screen.
enum ChatHistory {
    private static let filename = "chat_history.json"

    private static func documentsDirectory() -> URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }

    private static func fileURL() -> URL {
        documentsDirectory().appendingPathComponent(filename)
    }

    static func load() -> [ChatMessage] {
        let url = fileURL()
        guard FileManager.default.fileExists(atPath: url.path) else { return [] }
        do {
            let data = try Data(contentsOf: url)
            return try JSONDecoder().decode([ChatMessage].self, from: data)
        } catch {
            print("ChatHistory: failed to load, starting fresh: \(error)")
            return []
        }
    }

    static func save(_ messages: [ChatMessage]) {
        do {
            let data = try JSONEncoder().encode(messages)
            // Write to a temp file first so a crash mid-write never corrupts the saved history.
            let tmpURL = documentsDirectory().appendingPathComponent("\(filename).tmp")
            try data.write(to: tmpURL, options: .atomic)
            _ = try? FileManager.default.removeItem(at: fileURL())
            try FileManager.default.moveItem(at: tmpURL, to: fileURL())
        } catch {
            print("ChatHistory: failed to save: \(error)")
        }
    }

    static func clear() {
        try? FileManager.default.removeItem(at: fileURL())
    }
}
