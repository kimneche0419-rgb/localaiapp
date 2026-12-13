package com.example.llama

import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL

/**
 * The model this app ships pointed at by default: Qwen2.5-1.5B-Instruct, Q4_K_M quant.
 * Good speed/quality balance for on-device chat (~1.0GB, runs on most phones with 3GB+ free RAM).
 *
 * Downloaded straight from Hugging Face on first launch into the app's private `models/`
 * directory; no API key needed (public, ungated, Apache-2.0 weights).
 */
object DefaultModel {
    private const val TAG = "DefaultModel"

    const val FILENAME = "Qwen2.5-1.5B-Instruct-Q4_K_M.gguf"
    private const val URL_STR =
        "https://huggingface.co/bartowski/Qwen2.5-1.5B-Instruct-GGUF/resolve/main/$FILENAME?download=true"

    /**
     * Downloads [FILENAME] into [modelsDir] if not already present.
     * Reports progress via [onProgress] (bytes downloaded, total bytes; total may be -1 if unknown).
     * Downloads to a `.part` file first and renames atomically on success, so a cancelled/killed
     * download never leaves a corrupt file that looks complete.
     */
    suspend fun ensureDownloaded(
        modelsDir: File,
        onProgress: (downloaded: Long, total: Long) -> Unit
    ): File = withContext(Dispatchers.IO) {
        val dest = File(modelsDir, FILENAME)
        if (dest.exists()) {
            Log.i(TAG, "Default model already present: ${dest.path}")
            return@withContext dest
        }

        val partFile = File(modelsDir, "$FILENAME.part")
        val conn = (URL(URL_STR).openConnection() as HttpURLConnection).apply {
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
                throw IllegalStateException("HTTP $status while downloading model")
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
            Log.i(TAG, "Downloaded default model to ${dest.path}")
            dest
        } finally {
            conn.disconnect()
        }
    }
}
