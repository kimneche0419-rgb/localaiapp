package com.example.llama

import android.content.Context
import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * Persists the chat transcript to the app's private storage as plain JSON
 * (no DB dependency, keeps the APK small). One file, one conversation:
 * matches this app's single chat screen, no history list.
 */
object ChatHistory {
    private const val TAG = "ChatHistory"
    private const val FILENAME = "chat_history.json"

    private fun file(context: Context) = File(context.filesDir, FILENAME)

    suspend fun load(context: Context): List<Message> = withContext(Dispatchers.IO) {
        val f = file(context)
        if (!f.exists()) return@withContext emptyList()
        runCatching {
            val arr = JSONArray(f.readText())
            (0 until arr.length()).map { i ->
                val o = arr.getJSONObject(i)
                Message(o.getString("id"), o.getString("content"), o.getBoolean("isUser"))
            }
        }.onFailure { Log.w(TAG, "Failed to load chat history, starting fresh", it) }
            .getOrDefault(emptyList())
    }

    suspend fun save(context: Context, messages: List<Message>) = withContext(Dispatchers.IO) {
        runCatching {
            val arr = JSONArray()
            for (m in messages) {
                arr.put(
                    JSONObject()
                        .put("id", m.id)
                        .put("content", m.content)
                        .put("isUser", m.isUser)
                )
            }
            // Write to a temp file first so a crash mid-write never corrupts the saved history.
            val tmp = File(context.filesDir, "$FILENAME.tmp")
            tmp.writeText(arr.toString())
            tmp.renameTo(file(context))
        }.onFailure { Log.w(TAG, "Failed to save chat history", it) }
    }

    suspend fun clear(context: Context) = withContext(Dispatchers.IO) {
        file(context).delete()
    }
}
