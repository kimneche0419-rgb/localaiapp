package com.example.llama.schedule

import android.app.Service
import android.content.Intent
import android.os.IBinder
import android.util.Log
import com.example.llama.ConversationStore
import com.example.llama.EngineProvider
import com.example.llama.Message
import com.example.llama.NotificationHelper
import com.example.llama.WebInfo
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import java.util.UUID

/**
 * Runs one [ScheduledTask]'s prompt through the model and posts the result as a notification.
 * A foreground service because inference (model load + generation) can take well over the
 * ~10s limit background work gets, and may need to run even if [com.example.llama.MainActivity]
 * was never opened this boot.
 */
class ScheduledTaskService : Service() {
    private val scope = CoroutineScope(Dispatchers.Default + Job())

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val taskId = intent?.getLongExtra(AlarmReceiver.EXTRA_TASK_ID, -1L) ?: -1L
        if (taskId == -1L) {
            stopSelf()
            return START_NOT_STICKY
        }

        NotificationHelper.ensureChannel(this)
        startForeground(
            NotificationHelper.scheduledTaskProgressNotificationId(),
            NotificationHelper.buildProgressNotification(this, "예약된 질문을 처리하고 있어요...")
        )

        scope.launch {
            try {
                runTask(taskId)
            } catch (e: Exception) {
                Log.e(TAG, "Scheduled task $taskId failed", e)
            } finally {
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf(startId)
            }
        }
        return START_NOT_STICKY
    }

    private suspend fun runTask(taskId: Long) {
        val task = ScheduledTaskStore.find(this, taskId) ?: return

        val engine = EngineProvider.getReadyEngine(this)

        val prompt = when (val intent = WebInfo.detectIntent(task.prompt)) {
            is WebInfo.Intent.Weather ->
                WebInfo.buildAugmentedPrompt(task.prompt, WebInfo.fetchWeather(intent.location))
            is WebInfo.Intent.News ->
                WebInfo.buildAugmentedPrompt(task.prompt, WebInfo.fetchNews(intent.topic))
            is WebInfo.Intent.Search ->
                WebInfo.buildAugmentedPrompt(task.prompt, WebInfo.fetchSearch(intent.query))
            is WebInfo.Intent.Stock ->
                WebInfo.buildAugmentedPrompt(task.prompt, WebInfo.fetchStock(intent.symbol))
            null -> task.prompt
        }

        val result = StringBuilder()
        engine.sendUserPrompt(prompt)
            .collect { token -> result.append(token) }

        NotificationHelper.showResult(this, taskId, task.prompt, result.toString().ifBlank { "(응답 없음)" })

        // Also drop it into the active conversation so it shows up next time the user opens the app.
        val conversation = ConversationStore.getOrCreateActive(this)
        val history = ConversationStore.loadMessages(this, conversation.id).toMutableList()
        history.add(Message(UUID.randomUUID().toString(), task.prompt, true))
        history.add(Message(UUID.randomUUID().toString(), result.toString(), false))
        ConversationStore.saveMessages(this, conversation.id, history)

        if (task.repeatDaily) {
            AlarmScheduler.schedule(this, task) // re-arm for tomorrow
        } else {
            ScheduledTaskStore.update(this, task.copy(enabled = false))
        }
    }

    override fun onDestroy() {
        scope.cancel()
        super.onDestroy()
    }

    companion object {
        private const val TAG = "ScheduledTaskService"
    }
}
