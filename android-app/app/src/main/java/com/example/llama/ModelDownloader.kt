package com.example.llama

import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL

/**
 * Downloads a [ModelOption] into the app's private `models/` directory if not already present;
 * no API key needed (every catalog entry is public, ungated weights).
 */
object ModelDownloader {
    private const val TAG = "ModelDownloader"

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
    ): File = withContext(Dispatchers.IO) {
        val dest = File(modelsDir, model.filename)
        if (dest.exists()) {
            Log.i(TAG, "Model already present: ${dest.path}")
            return@withContext dest
        }

        val partFile = File(modelsDir, "${model.filename}.part")
        val conn = (URL(model.downloadUrl).openConnection() as HttpURLConnection).apply {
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
                throw IllegalStateException("HTTP $status while downloading ${model.displayName}")
            }
            val resuming = status == HttpURLConnection.HTTP_PARTIAL
            val alreadyHave = if (resuming) partFile.length() else 0L
            val contentLength = conn.contentLengthLong
            val total = if (contentLength >= 0) alreadyHave + contentLength else -1L

            if (!resuming && partFile.exists()) partFile.delete()

            RandomAccessFile(partFile, "rw").use { raf ->
                raf.seek(alreadyHave)
                conn.inputStream.use { input ->
                    val buffer = ByteArray(1 shl 16)
                    var downloaded = alreadyHave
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

            if (!partFile.renameTo(dest)) {
                partFile.copyTo(dest, overwrite = true)
                partFile.delete()
            }
            Log.i(TAG, "Downloaded ${model.displayName} to ${dest.path}")
            dest
        } finally {
            conn.disconnect()
        }
    }
}
