package com.example.llama.screen

import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.os.IBinder
import android.util.Log
import androidx.core.content.ContextCompat
import com.example.llama.ConversationStore
import com.example.llama.EngineProvider
import com.example.llama.Message
import com.example.llama.NotificationHelper
import com.example.llama.WebInfo
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeout
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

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

    private val confirmationReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            val requestId = intent.getLongExtra(SensitiveTapAction.EXTRA_REQUEST_ID, -1L)
            val approved = intent.getBooleanExtra(SensitiveTapAction.EXTRA_APPROVED, false)
            val notificationId = intent.getIntExtra(SensitiveTapAction.EXTRA_NOTIFICATION_ID, 0)
            pendingConfirmations.remove(requestId)?.complete(approved)
            NotificationHelper.cancel(this@ScreenActionService, notificationId)
        }
    }

    override fun onCreate() {
        super.onCreate()
        val filter = IntentFilter(SensitiveTapAction.ACTION_CONFIRM)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            ContextCompat.registerReceiver(this, confirmationReceiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)
        } else {
            @Suppress("UnspecifiedRegisterReceiverFlag")
            registerReceiver(confirmationReceiver, filter)
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val actionType = intent?.getStringExtra(EXTRA_ACTION_TYPE)
        val payload = intent?.getStringExtra(EXTRA_PAYLOAD)
        if (actionType == null || payload == null) {
            stopSelf()
            return START_NOT_STICKY
        }
        // What the user actually typed, kept separate from payload (the value extracted out of
        // it, e.g. just the app name or just the scroll direction) so the chat history shows
        // the real command instead of a bare keyword like "HOME" or "down".
        val displayMessage = intent.getStringExtra(EXTRA_DISPLAY_MESSAGE) ?: payload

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
                runAction(actionType, payload, displayMessage)
            } catch (e: Exception) {
                Log.e(TAG, "Screen action '$actionType' failed", e)
            } finally {
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf(startId)
            }
        }
        return START_NOT_STICKY
    }

    private suspend fun runAction(actionType: String, payload: String, displayMessage: String) {
        val service = AiAccessibilityService.instance
        val taskId = System.currentTimeMillis()

        // userMsg is always the real text the user typed (displayMessage), never the bare value
        // extracted out of it for execution (payload) -- otherwise the chat history would show
        // confusing fragments like "HOME" or "down" instead of "홈으로 가줘"/"아래로 스크롤해줘".
        val userMsg = displayMessage
        val result = when (actionType) {
            ACTION_TAP ->
                if (ScreenIntent.isSensitiveTapTarget(payload) && !requestConfirmation(payload)) {
                    "승인하지 않거나 응답이 없어 실행하지 않았어요."
                } else if (service?.tapOnText(payload) == true) {
                    "'$payload' 눌렀어요."
                } else {
                    "'$payload'를 화면에서 찾지 못했어요."
                }
            ACTION_TYPE ->
                if (service?.typeText(payload) == true) "'$payload' 입력했어요."
                else "포커스된 입력칸을 찾지 못했어요. 먼저 입력칸을 탭해 주세요."
            ACTION_READ -> {
                val dump = service?.dumpScreenText() ?: "(접근성 서비스가 꺼져 있어서 화면을 읽을 수 없음)"
                val engine = EngineProvider.getReadyEngine(this)
                val prompt = WebInfo.buildAugmentedPrompt(payload, dump)
                val generated = StringBuilder()
                engine.sendUserPrompt(prompt).collect { token -> generated.append(token) }
                generated.toString().ifBlank { "(응답 없음)" }
            }
            ACTION_OPEN_APP -> openApp(payload)
            ACTION_GLOBAL ->
                if (service?.performGlobal(ScreenIntent.GlobalActionType.valueOf(payload)) == true) {
                    "실행했어요."
                } else {
                    "접근성 서비스가 꺼져 있거나 실행하지 못했어요."
                }
            ACTION_SCROLL ->
                if (service?.scrollScreen(payload == "down") == true) "스크롤했어요."
                else "스크롤할 수 있는 영역을 찾지 못했어요."
            else -> return
        }

        NotificationHelper.showResult(this, taskId, userMsg, result)

        val conversation = ConversationStore.getOrCreateActive(this)
        val history = ConversationStore.loadMessages(this, conversation.id).toMutableList()
        history.add(Message(UUID.randomUUID().toString(), userMsg, true))
        history.add(Message(UUID.randomUUID().toString(), result, false))
        ConversationStore.saveMessages(this, conversation.id, history)
    }

    /**
     * Posts an approval-card notification and suspends until the user taps 승인/취소 on it, or
     * [CONFIRMATION_TIMEOUT_MS] passes with no response (treated the same as 취소, so a sensitive
     * action never executes just because the user didn't see the notification in time).
     */
    private suspend fun requestConfirmation(target: String): Boolean {
        val requestId = System.currentTimeMillis()
        val deferred = CompletableDeferred<Boolean>()
        pendingConfirmations[requestId] = deferred
        NotificationHelper.showSensitiveActionConfirmation(this, requestId, target)
        return try {
            withTimeout(CONFIRMATION_TIMEOUT_MS) { deferred.await() }
        } catch (e: TimeoutCancellationException) {
            false
        } finally {
            pendingConfirmations.remove(requestId)
        }
    }

    /**
     * Resolves [appName] against installed launcher apps and starts it. Uses a `<queries>`
     * manifest declaration (not the much broader QUERY_ALL_PACKAGES permission) to see launcher
     * activities on Android 11+'s package-visibility-restricted model -- the minimal, standard
     * way to "see what's installed to launch it by name" without requesting full package list
     * visibility.
     */
    private fun openApp(appName: String): String {
        val launcherIntent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
        val match = packageManager.queryIntentActivities(launcherIntent, 0)
            .firstOrNull { it.loadLabel(packageManager).toString().contains(appName, ignoreCase = true) }
            ?: return "'$appName' 앱을 찾지 못했어요."
        val launch = packageManager.getLaunchIntentForPackage(match.activityInfo.packageName)
            ?: return "'$appName'을(를) 실행하지 못했어요."
        launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        startActivity(launch)
        return "'${match.loadLabel(packageManager)}' 열었어요."
    }

    override fun onDestroy() {
        unregisterReceiver(confirmationReceiver)
        scope.cancel()
        super.onDestroy()
    }

    companion object {
        private const val TAG = "ScreenActionService"
        private const val CONFIRMATION_TIMEOUT_MS = 60_000L
        private val pendingConfirmations = ConcurrentHashMap<Long, CompletableDeferred<Boolean>>()
        private const val SCREEN_ACTION_DELAY_MS = 3000L
        const val EXTRA_ACTION_TYPE = "action_type"
        const val EXTRA_PAYLOAD = "payload"
        const val EXTRA_DISPLAY_MESSAGE = "display_message"
        const val ACTION_TAP = "tap"
        const val ACTION_TYPE = "type"
        const val ACTION_READ = "read"
        const val ACTION_OPEN_APP = "open_app"
        const val ACTION_GLOBAL = "global"
        const val ACTION_SCROLL = "scroll"
    }
}
