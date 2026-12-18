package com.example.llama

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import java.io.OutputStreamWriter

/**
 * Reads/writes files inside the one folder the user explicitly granted via Storage Access
 * Framework's directory picker (see [AppPreferences.getWorkingFolderUri]) -- the AI never gets
 * broader filesystem access than that single user-chosen directory, never the whole device
 * storage (no MANAGE_EXTERNAL_STORAGE, which would also need a separate, heavily-scrutinized
 * special permission grant and expose everything on the device, not just one folder the user
 * picked specifically for this purpose).
 */
object FileAccess {
    sealed class WriteResult {
        data class Success(val fileName: String, val bytesWritten: Int) : WriteResult()
        object NoFolderGranted : WriteResult()
        data class Error(val message: String) : WriteResult()
    }

    fun hasWorkingFolder(context: Context): Boolean = workingFolder(context) != null

    private fun workingFolder(context: Context): DocumentFile? {
        val uriString = AppPreferences.getWorkingFolderUri(context) ?: return null
        val uri = runCatching { Uri.parse(uriString) }.getOrNull() ?: return null
        return DocumentFile.fromTreeUri(context, uri)?.takeIf { it.isDirectory && it.canWrite() }
    }

    /** Creates [fileName] if missing, or overwrites it (delete-then-recreate, since most SAF
     * providers rename rather than replace on a plain createFile() of an existing name) with
     * [content]. */
    fun writeFile(context: Context, fileName: String, content: String): WriteResult {
        val folder = workingFolder(context) ?: return WriteResult.NoFolderGranted
        return runCatching {
            folder.findFile(fileName)?.delete()
            val file = folder.createFile("text/plain", fileName)
                ?: return WriteResult.Error("'$fileName' 파일을 만들지 못했어요.")
            val stream = context.contentResolver.openOutputStream(file.uri)
                ?: return WriteResult.Error("파일을 쓸 수 없어요.")
            stream.use { out -> OutputStreamWriter(out, Charsets.UTF_8).use { it.write(content) } }
            WriteResult.Success(fileName, content.toByteArray(Charsets.UTF_8).size)
        }.getOrElse { WriteResult.Error(it.message ?: "알 수 없는 오류") }
    }

    /** Reads [fileName]'s text content from the working folder, or null if missing/unreadable.
     * Bounded read (not the whole file) for the same reason chat attachments are bounded -- an
     * unexpectedly huge file in the folder shouldn't be able to OOM the app. */
    fun readFile(context: Context, fileName: String, maxBytes: Int = 200_000): String? {
        val folder = workingFolder(context) ?: return null
        val file = folder.findFile(fileName) ?: return null
        return runCatching {
            context.contentResolver.openInputStream(file.uri)?.use { input ->
                String(input.readNBytes(maxBytes), Charsets.UTF_8)
            }
        }.getOrNull()
    }

    /** File names currently in the working folder, for showing the user what's there. */
    fun listFiles(context: Context): List<String> {
        val folder = workingFolder(context) ?: return emptyList()
        return folder.listFiles().filter { it.isFile }.mapNotNull { it.name }
    }
}
