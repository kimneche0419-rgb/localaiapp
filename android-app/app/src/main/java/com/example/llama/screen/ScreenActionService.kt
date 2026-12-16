package com.example.llama.screen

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
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.util.UUID

/**
 * Runs a chat-triggered screen command (tap/type/read) as a foreground service, *after* the
 * countdown the user was given to switch to their target app.
 *
 * Why a service and not a plain coroutine on MainActivity: once the user actually leaves AiChat
 * (the whole point of the countdown), AiChat has no visible Activity and no foreground service,
 * so Android can starve a plain Activity-scoped coroutine of CPU indefinitely -- confirmed via
 * thread dump: the coroutine ends up parked with zero runnable work on every dispatcher thread,
 * and never completes, even for actions that don't call the model. A foreground service gets the
 * same elevated scheduling priority [ScheduledTaskService] already relies on for the same reason.
 */
class ScreenActionService : Service() {
    private val scope = CoroutineScope(Dispatchers.Default + Job())

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val actionType = intent?.getStringExtra(EXTRA_ACTION_TYPE)
        val payload = intent?.getStringExtra(EXTRA_PAYLOAD)
        if (actionType == null || payload == null) {
            stopSelf()
            return START_NOT_STICKY
        }

        NotificationHelper.ensureChannel(this)
        startForeground(
            NotificationHelper.screenActionProgressNotificationId(),
            NotificationHelper.buildProgressNotification(this, "곧 화면 명령을 실행해요 -- 원하는 화면으로 전환해 주세요...")
        )

        scope.launch {
            try {
                // Countdown lives here, inside the foreground service's own coroutine, not on
                // MainActivity: this service already has elevated scheduling priority from
                // startForeground() above, so it keeps running at full speed once the user
                // actually switches away, instead of risking the starvation a plain
                // Activity-scoped delay would hit at exactly that moment.
                delay(SCREEN_ACTION_DELAY_MS)
                runAction(actionType, payload)
            } catch (e: Exception) {
                Log.e(TAG, "Screen action '$actionType' failed", e)
            } finally {
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf(startId)
            }
        }
        return START_NOT_STICKY
    }

    private suspend fun runAction(actionType: String, payload: String) {
        val service = AiAccessibilityService.instance
        val taskId = System.currentTimeMillis()

        val (userMsg, result) = when (actionType) {
            ACTION_TAP -> payload to (
                if (service?.tapOnText(payload) == true) "'$payload' 눌렀어요."
                else "'$payload'를 화면에서 찾지 못했어요."
                )
            ACTION_TYPE -> payload to (
                if (service?.typeText(payload) == true) "'$payload' 입력했어요."
                else "포커스된 입력칸을 찾지 못했어요. 먼저 입력칸을 탭해 주세요."
                )
            ACTION_READ -> {
                val dump = service?.dumpScreenText() ?: "(접근성 서비스가 꺼져 있어서 화면을 읽을 수 없음)"
                val engine = EngineProvider.getReadyEngine(this)
                val prompt = WebInfo.buildAugmentedPrompt(payload, dump)
                val generated = StringBuilder()
                engine.sendUserPrompt(prompt).collect { token -> generated.append(token) }
                payload to generated.toString().ifBlank { "(응답 없음)" }
            }
            else -> return
        }

        NotificationHelper.showResult(this, taskId, userMsg, result)

        val conversation = ConversationStore.getOrCreateActive(this)
        val history = ConversationStore.loadMessages(this, conversation.id).toMutableList()
        history.add(Message(UUID.randomUUID().toString(), userMsg, true))
        history.add(Message(UUID.randomUUID().toString(), result, false))
        ConversationStore.saveMessages(this, conversation.id, history)
    }

    override fun onDestroy() {
        scope.cancel()
        super.onDestroy()
    }

    companion object {
        private const val TAG = "ScreenActionService"
        private const val SCREEN_ACTION_DELAY_MS = 3000L
        const val EXTRA_ACTION_TYPE = "action_type"
        const val EXTRA_PAYLOAD = "payload"
        const val ACTION_TAP = "tap"
        const val ACTION_TYPE = "type"
        const val ACTION_READ = "read"
    }
}
