package com.example.llama.schedule

import android.content.Context
import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/** Persists scheduled tasks to the app's private storage as plain JSON. */
object ScheduledTaskStore {
    private const val TAG = "ScheduledTaskStore"
    private const val FILENAME = "scheduled_tasks.json"

    private fun file(context: Context) = File(context.filesDir, FILENAME)

    suspend fun load(context: Context): List<ScheduledTask> = withContext(Dispatchers.IO) {
        val f = file(context)
        if (!f.exists()) return@withContext emptyList()
        runCatching {
            val arr = JSONArray(f.readText())
            (0 until arr.length()).map { i ->
                val o = arr.getJSONObject(i)
                ScheduledTask(
                    id = o.getLong("id"),
                    prompt = o.getString("prompt"),
                    hour = o.getInt("hour"),
                    minute = o.getInt("minute"),
                    repeatDaily = o.getBoolean("repeatDaily"),
                    enabled = o.optBoolean("enabled", true)
                )
            }
        }.onFailure { Log.w(TAG, "Failed to load scheduled tasks, starting fresh", it) }
            .getOrDefault(emptyList())
    }

    suspend fun save(context: Context, tasks: List<ScheduledTask>) = withContext(Dispatchers.IO) {
        runCatching {
            val arr = JSONArray()
            for (t in tasks) {
                arr.put(
                    JSONObject()
                        .put("id", t.id)
                        .put("prompt", t.prompt)
                        .put("hour", t.hour)
                        .put("minute", t.minute)
                        .put("repeatDaily", t.repeatDaily)
                        .put("enabled", t.enabled)
                )
            }
            val tmp = File(context.filesDir, "$FILENAME.tmp")
            tmp.writeText(arr.toString())
            if (!tmp.renameTo(file(context))) Log.w(TAG, "Failed to replace $FILENAME (rename returned false)")
        }.onFailure { Log.w(TAG, "Failed to save scheduled tasks", it) }
    }

    // Guards the load -> mutate -> save cycle in add/remove/update below. Without this, deleting
    // two tasks in quick succession (each delete launches its own coroutine from
    // ScheduledTasksActivity) can have one coroutine's load() run before the other's save()
    // lands, silently dropping whichever mutation finishes last.
    private val mutex = Mutex()

    suspend fun add(context: Context, task: ScheduledTask): Unit = mutex.withLock {
        save(context, load(context) + task)
    }

    suspend fun remove(context: Context, taskId: Long): Unit = mutex.withLock {
        save(context, load(context).filterNot { it.id == taskId })
    }

    suspend fun update(context: Context, task: ScheduledTask): Unit = mutex.withLock {
        save(context, load(context).map { if (it.id == task.id) task else it })
    }

    suspend fun find(context: Context, taskId: Long): ScheduledTask? =
        load(context).find { it.id == taskId }
}
