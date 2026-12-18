package com.example.llama

import android.content.Context
import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.UUID

/**
 * Multiple conversations, each persisted as its own JSON file in the app's private storage
 * (no DB dependency, keeps the APK small), plus a small index file for the list/title/ordering.
 */
object ConversationStore {
    private const val TAG = "ConversationStore"
    private const val INDEX_FILENAME = "conversations_index.json"
    private const val LEGACY_HISTORY_FILENAME = "chat_history.json"
    private const val TITLE_MAX_LEN = 24

    private fun indexFile(context: Context) = File(context.filesDir, INDEX_FILENAME)
    private fun messagesFile(context: Context, conversationId: String) =
        File(context.filesDir, "chat_$conversationId.json")

    // Guards every read-modify-write cycle on the index file (load -> mutate -> save), including
    // the legacy-migration check below, which also writes it. Without this, two concurrent
    // callers (e.g. a message-send's saveMessages() racing a new-chat create(), both routine user
    // actions) can each load a pre-mutation snapshot and save their own version back, silently
    // dropping the other's update (lost-update race) -- not a native lock, just coroutine-level,
    // since all callers already go through Dispatchers.IO from this one process.
    private val indexMutex = Mutex()

    /** All conversations, most recently active first. */
    suspend fun list(context: Context): List<Conversation> = withContext(Dispatchers.IO) {
        indexMutex.withLock {
            migrateLegacyHistoryIfNeeded(context)
            loadIndex(context).sortedByDescending { it.updatedAt }
        }
    }

    /** The most recently active conversation, or a fresh one if there are none yet. */
    suspend fun getOrCreateActive(context: Context): Conversation = withContext(Dispatchers.IO) {
        indexMutex.withLock {
            migrateLegacyHistoryIfNeeded(context)
            loadIndex(context).maxByOrNull { it.updatedAt } ?: createLocked(context)
        }
    }

    suspend fun create(context: Context): Conversation = withContext(Dispatchers.IO) {
        indexMutex.withLock { createLocked(context) }
    }

    private fun createLocked(context: Context): Conversation {
        val now = System.currentTimeMillis()
        val conversation = Conversation(id = UUID.randomUUID().toString(), title = "새 대화", createdAt = now, updatedAt = now)
        saveIndex(context, loadIndex(context) + conversation)
        return conversation
    }

    suspend fun loadMessages(context: Context, conversationId: String): List<Message> = withContext(Dispatchers.IO) {
        readMessages(messagesFile(context, conversationId))
    }

    suspend fun saveMessages(context: Context, conversationId: String, messages: List<Message>) =
        withContext(Dispatchers.IO) {
            writeMessages(context, messagesFile(context, conversationId), messages)

            indexMutex.withLock {
                val index = loadIndex(context).toMutableList()
                val i = index.indexOfFirst { it.id == conversationId }
                if (i != -1) {
                    val autoTitle = messages.firstOrNull { it.isUser }?.content?.let { titleFrom(it) }
                    index[i] = index[i].copy(
                        updatedAt = System.currentTimeMillis(),
                        title = autoTitle ?: index[i].title
                    )
                    saveIndex(context, index)
                }
            }
        }

    suspend fun delete(context: Context, conversationId: String) = withContext(Dispatchers.IO) {
        messagesFile(context, conversationId).delete()
        indexMutex.withLock {
            saveIndex(context, loadIndex(context).filterNot { it.id == conversationId })
        }
    }

    private fun titleFrom(firstUserMessage: String): String {
        val oneLine = firstUserMessage.trim().replace("\n", " ")
        return if (oneLine.length > TITLE_MAX_LEN) oneLine.take(TITLE_MAX_LEN) + "…" else oneLine.ifEmpty { "새 대화" }
    }

    private fun readMessages(file: File): List<Message> {
        if (!file.exists()) return emptyList()
        return runCatching {
            val arr = JSONArray(file.readText())
            (0 until arr.length()).map { i ->
                val o = arr.getJSONObject(i)
                Message(
                    o.getString("id"),
                    o.getString("content"),
                    o.getBoolean("isUser"),
                    imagePath = o.optString("imagePath", null)
                )
            }
        }.onFailure { Log.w(TAG, "Failed to load ${file.name}, starting fresh", it) }
            .getOrDefault(emptyList())
    }

    private fun writeMessages(context: Context, target: File, messages: List<Message>) {
        runCatching {
            val arr = JSONArray()
            for (m in messages) {
                val o = JSONObject().put("id", m.id).put("content", m.content).put("isUser", m.isUser)
                if (m.imagePath != null) o.put("imagePath", m.imagePath)
                arr.put(o)
            }
            // Write to a temp file first so a crash mid-write never corrupts the saved history.
            val tmp = File(context.filesDir, "${target.name}.tmp")
            tmp.writeText(arr.toString())
            if (!tmp.renameTo(target)) Log.w(TAG, "Failed to replace ${target.name} (rename returned false)")
        }.onFailure { Log.w(TAG, "Failed to save ${target.name}", it) }
    }

    private fun loadIndex(context: Context): List<Conversation> {
        val f = indexFile(context)
        if (!f.exists()) return emptyList()
        return runCatching {
            val arr = JSONArray(f.readText())
            (0 until arr.length()).map { i ->
                val o = arr.getJSONObject(i)
                Conversation(o.getString("id"), o.getString("title"), o.getLong("createdAt"), o.getLong("updatedAt"))
            }
        }.onFailure { Log.w(TAG, "Failed to load conversation index", it) }.getOrDefault(emptyList())
    }

    private fun saveIndex(context: Context, conversations: List<Conversation>) {
        runCatching {
            val arr = JSONArray()
            for (c in conversations) {
                arr.put(
                    JSONObject()
                        .put("id", c.id)
                        .put("title", c.title)
                        .put("createdAt", c.createdAt)
                        .put("updatedAt", c.updatedAt)
                )
            }
            val tmp = File(context.filesDir, "$INDEX_FILENAME.tmp")
            tmp.writeText(arr.toString())
            if (!tmp.renameTo(indexFile(context))) Log.w(TAG, "Failed to replace $INDEX_FILENAME (rename returned false)")
        }.onFailure { Log.w(TAG, "Failed to save conversation index", it) }
    }

    /** One-time upgrade: a pre-existing single-thread chat_history.json becomes the user's first conversation. */
    private fun migrateLegacyHistoryIfNeeded(context: Context) {
        val legacy = File(context.filesDir, LEGACY_HISTORY_FILENAME)
        if (!legacy.exists()) return
        if (loadIndex(context).isNotEmpty()) {
            legacy.delete()
            return
        }
        val messages = readMessages(legacy)
        if (messages.isNotEmpty()) {
            val now = System.currentTimeMillis()
            val conversation = Conversation(
                id = UUID.randomUUID().toString(),
                title = messages.firstOrNull { it.isUser }?.content?.let { titleFrom(it) } ?: "새 대화",
                createdAt = now,
                updatedAt = now
            )
            writeMessages(context, messagesFile(context, conversation.id), messages)
            saveIndex(context, listOf(conversation))
        }
        legacy.delete()
    }
}
