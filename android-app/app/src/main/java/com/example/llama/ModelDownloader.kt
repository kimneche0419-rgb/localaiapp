package com.example.llama

import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.File
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.ConcurrentHashMap

/**
 * Downloads a [ModelOption] into the app's private `models/` directory if not already present;
 * no API key needed (every catalog entry is public, ungated weights).
 */
object ModelDownloader {
    private const val TAG = "ModelDownloader"

    // One lock per model filename: ModelsActivity's manual download and EngineProvider's
    // on-demand download (triggered by a scheduled task firing in the background) call this
    // independently with no shared coordination otherwise. Without this, both can end up with
    // their own RandomAccessFile open on the *same* .part file at once, each seeking/writing at
    // offsets computed from their own start time -- an unsynchronized concurrent write race that
    // corrupts the file, which then gets renamed over `dest` as if it were a valid complete model.
    private val locksByFilename = ConcurrentHashMap<String, Mutex>()

    /**
     * Downloads [model] into [modelsDir] if not already present.
     * Reports progress via [onProgress] (bytes downloaded, total bytes; total may be -1 if unknown).
     * Downloads to a `.part` file first and renames atomically on success, so a cancelled/killed
     * download never leaves a corrupt file that looks complete.
     */
    suspend fun ensureDownloaded(
        modelsDir: File,
        model: ModelOption,
        onProgress: (downloaded: Long, total: Long) -> Unit
    ): File = ensureFileDownloaded(modelsDir, model.filename, model.downloadUrl, model.displayName, onProgress)

    /** Downloads [model]'s vision projector (mmproj) file into [modelsDir] if not already
     * present. Only call for a [ModelOption.supportsVision] entry -- throws otherwise. */
    suspend fun ensureMmprojDownloaded(
        modelsDir: File,
        model: ModelOption,
        onProgress: (downloaded: Long, total: Long) -> Unit
    ): File {
        val mmprojFilename = requireNotNull(model.mmprojFilename) { "${model.displayName} has no mmproj file" }
        val mmprojUrl = requireNotNull(model.mmprojDownloadUrl)
        return ensureFileDownloaded(modelsDir, mmprojFilename, mmprojUrl, "${model.displayName} (이미지 인식기)", onProgress)
    }

    private suspend fun ensureFileDownloaded(
        modelsDir: File,
        filename: String,
        downloadUrl: String,
        displayName: String,
        onProgress: (downloaded: Long, total: Long) -> Unit
    ): File = withContext(Dispatchers.IO) {
        val lock = locksByFilename.getOrPut(filename) { Mutex() }
        lock.withLock { downloadLocked(modelsDir, filename, downloadUrl, displayName, onProgress) }
    }

    private suspend fun downloadLocked(
        modelsDir: File,
        filename: String,
        downloadUrl: String,
        displayName: String,
        onProgress: (downloaded: Long, total: Long) -> Unit
    ): File {
        val dest = File(modelsDir, filename)
        if (dest.exists()) {
            Log.i(TAG, "Model already present: ${dest.path}")
            return dest
        }

        val partFile = File(modelsDir, "$filename.part")
        val conn = (URL(downloadUrl).openConnection() as HttpURLConnection).apply {
            instanceFollowRedirects = true
            connectTimeout = 15_000
            readTimeout = 15_000
            // Resume a partial download if one exists from a previous attempt.
            if (partFile.exists()) {
                setRequestProperty("Range", "bytes=${partFile.length()}-")
            }
        }

        try {
            val status = conn.responseCode
            if (status !in 200..299 && status != HttpURLConnection.HTTP_PARTIAL) {
                throw IllegalStateException("HTTP $status while downloading $displayName")
            }
            val resuming = status == HttpURLConnection.HTTP_PARTIAL
            val alreadyHave = if (resuming) partFile.length() else 0L
            val contentLength = conn.contentLengthLong
            val total = if (contentLength >= 0) alreadyHave + contentLength else -1L

            if (!resuming && partFile.exists()) partFile.delete()

            var downloaded = alreadyHave
            RandomAccessFile(partFile, "rw").use { raf ->
                raf.seek(alreadyHave)
                conn.inputStream.use { input ->
                    val buffer = ByteArray(1 shl 16)
                    var lastReportedPercent = -1
                    while (true) {
                        val read = input.read(buffer)
                        if (read == -1) break
                        raf.write(buffer, 0, read)
                        downloaded += read
                        val percent = if (total > 0) (downloaded * 100 / total).toInt() else -1
                        if (percent != lastReportedPercent) {
                            lastReportedPercent = percent
                            onProgress(downloaded, total)
                        }
                    }
                }
            }

            // A dropped connection (flaky network, server truncation) surfaces as a plain EOF
            // (read() == -1), not necessarily an IOException -- without this check the loop above
            // would exit "normally" on a short stream and the partial file would get renamed to
            // `dest` as if it were a complete, valid model, with no later re-validation (the only
            // "already downloaded" check anywhere is dest.exists()). Leaves partFile in place so
            // the next attempt resumes instead of restarting from zero.
            if (total > 0 && downloaded != total) {
                throw IllegalStateException(
                    "Incomplete download for $displayName: $downloaded/$total bytes"
                )
            }

            if (!partFile.renameTo(dest)) {
                partFile.copyTo(dest, overwrite = true)
                partFile.delete()
            }
            Log.i(TAG, "Downloaded $displayName to ${dest.path}")
            return dest
        } finally {
            conn.disconnect()
        }
    }
}
