import Foundation

/// The model this app ships pointed at by default: Qwen2.5-1.5B-Instruct, Q4_K_M quant.
/// Good speed/quality balance for on-device chat (~1.0GB, runs on most iPhones with 3GB+ free RAM).
///
/// Downloaded straight from Hugging Face on first launch into the app's Documents directory;
/// no API key needed (public, ungated, Apache-2.0 weights). Uses `URLSessionDownloadTask`
/// (OS-managed, efficient for large files) with `resumeData` persisted across launches so a
/// killed/interrupted download picks up where it left off.
enum DefaultModel {
    static let filename = "Qwen2.5-1.5B-Instruct-Q4_K_M.gguf"
    private static let urlString =
        "https://huggingface.co/bartowski/Qwen2.5-1.5B-Instruct-GGUF/resolve/main/\(filename)?download=true"

    private static func documentsDirectory() -> URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }

    private static func resumeDataURL() -> URL {
        documentsDirectory().appendingPathComponent("\(filename).resume")
    }

    /// Downloads `filename` into Documents if not already present.
    /// Reports progress via `onProgress` (bytes downloaded, total bytes; total is nil if unknown).
    static func ensureDownloaded(
        onProgress: @escaping (_ downloaded: Int64, _ total: Int64?) -> Void
    ) async throws -> URL {
        let dest = documentsDirectory().appendingPathComponent(filename)
        if FileManager.default.fileExists(atPath: dest.path) {
            return dest
        }
        guard let url = URL(string: urlString) else { throw URLError(.badURL) }

        let delegate = DownloadDelegate(onProgress: onProgress)
        let session = URLSession(configuration: .default, delegate: delegate, delegateQueue: nil)

        let resumeData = try? Data(contentsOf: resumeDataURL())
        let task = resumeData != nil
            ? session.downloadTask(withResumeData: resumeData!)
            : session.downloadTask(with: url)

        let tmpLocation: URL = try await withCheckedThrowingContinuation { continuation in
            delegate.continuation = continuation
            task.resume()
        }

        try? FileManager.default.removeItem(at: resumeDataURL())
        try FileManager.default.moveItem(at: tmpLocation, to: dest)
        return dest
    }

    private final class DownloadDelegate: NSObject, URLSessionDownloadDelegate {
        let onProgress: (Int64, Int64?) -> Void
        var continuation: CheckedContinuation<URL, Error>?
        private var lastReportedPercent = -1

        init(onProgress: @escaping (Int64, Int64?) -> Void) {
            self.onProgress = onProgress
        }

        func urlSession(
            _ session: URLSession,
            downloadTask: URLSessionDownloadTask,
            didWriteData bytesWritten: Int64,
            totalBytesWritten: Int64,
            totalBytesExpectedToWrite: Int64
        ) {
            let total: Int64? = totalBytesExpectedToWrite > 0 ? totalBytesExpectedToWrite : nil
            let percent = total.map { Int(totalBytesWritten * 100 / $0) } ?? -1
            if percent != lastReportedPercent {
                lastReportedPercent = percent
                onProgress(totalBytesWritten, total)
            }
        }

        func urlSession(
            _ session: URLSession,
            downloadTask: URLSessionDownloadTask,
            didFinishDownloadingTo location: URL
        ) {
            // `location` is deleted once this delegate method returns, so move it to a stable
            // temp location the caller can pick up after the continuation resumes.
            let stable = FileManager.default.temporaryDirectory
                .appendingPathComponent(UUID().uuidString)
                .appendingPathExtension("gguf")
            do {
                try FileManager.default.moveItem(at: location, to: stable)
                continuation?.resume(returning: stable)
            } catch {
                continuation?.resume(throwing: error)
            }
            continuation = nil
        }

        func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
            guard let error else { return }
            if let resumeData = (error as NSError).userInfo[NSURLSessionDownloadTaskResumeData] as? Data {
                try? resumeData.write(to: DefaultModel.resumeDataURL())
            }
            continuation?.resume(throwing: error)
            continuation = nil
        }
    }
}
