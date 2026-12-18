package com.example.llama

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.ContextCompat
import com.example.llama.screen.SensitiveTapAction

/** Creates the notification channel and posts/updates scheduled-task notifications. */
object NotificationHelper {
    const val CHANNEL_ID = "scheduled_tasks"
    // Two distinct IDs: ScheduledTaskService and ScreenActionService are independent foreground
    // services that can legitimately run at the same time (e.g. an alarm fires while a chat
    // screen-control countdown is in flight). They used to share one hardcoded ID, so whichever
    // finished first called stopForeground(STOP_FOREGROUND_REMOVE), which cancels that ID
    // system-wide -- silently ripping the other, still-running service's visible notification
    // out from under it.
    private const val SCHEDULED_TASK_PROGRESS_NOTIFICATION_ID = 1
    private const val SCREEN_ACTION_PROGRESS_NOTIFICATION_ID = 2

    fun ensureChannel(context: Context) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        if (manager.getNotificationChannel(CHANNEL_ID) != null) return
        val channel = NotificationChannel(
            CHANNEL_ID,
            "예약된 AI 작업",
            NotificationManager.IMPORTANCE_DEFAULT
        ).apply {
            description = "예약 시각에 실행된 AI 답변 알림"
        }
        manager.createNotificationChannel(channel)
    }

    /** Ongoing notification shown while a scheduled task is running (required for a foreground service). */
    fun buildProgressNotification(context: Context, label: String) =
        NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(R.drawable.outline_alarm_24)
            .setContentTitle("예약 작업 실행 중")
            .setContentText(label)
            .setOngoing(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()

    fun scheduledTaskProgressNotificationId() = SCHEDULED_TASK_PROGRESS_NOTIFICATION_ID

    fun screenActionProgressNotificationId() = SCREEN_ACTION_PROGRESS_NOTIFICATION_ID

    fun showResult(context: Context, taskId: Long, prompt: String, result: String) {
        ensureChannel(context)
        val openAppIntent = Intent(context, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        val pendingIntent = PendingIntent.getActivity(
            context,
            taskId.hashCode(),
            openAppIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val notification = NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(R.drawable.outline_alarm_24)
            .setContentTitle(prompt)
            .setContentText(result)
            .setStyle(NotificationCompat.BigTextStyle().bigText(result))
            .setContentIntent(pendingIntent)
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_DEFAULT)
            .build()

        postIfAllowed(context, taskId.hashCode(), notification)
    }

    /**
     * An approval-card style notification shown before tapping anything whose label suggests a
     * payment/money-transfer/irreversible action (see [com.example.llama.screen.ScreenIntent.
     * isSensitiveTapTarget]) -- mirroring how commercial phone-control assistants pause for
     * explicit confirmation before these specifically, rather than auto-executing every command
     * the same way. [requestId] round-trips through the action buttons' PendingIntents so
     * [com.example.llama.screen.ScreenActionService] can resolve the matching suspended request.
     */
    fun showSensitiveActionConfirmation(context: Context, requestId: Long, target: String) {
        ensureChannel(context)
        val notificationId = requestId.hashCode()

        fun confirmIntent(approved: Boolean) = Intent(SensitiveTapAction.ACTION_CONFIRM).apply {
            setPackage(context.packageName)
            putExtra(SensitiveTapAction.EXTRA_REQUEST_ID, requestId)
            putExtra(SensitiveTapAction.EXTRA_APPROVED, approved)
            putExtra(SensitiveTapAction.EXTRA_NOTIFICATION_ID, notificationId)
        }

        fun confirmPendingIntent(approved: Boolean) = PendingIntent.getBroadcast(
            context,
            requestId.hashCode() * 2 + (if (approved) 1 else 0),
            confirmIntent(approved),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val notification = NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(R.drawable.outline_alarm_24)
            .setContentTitle("승인이 필요해요")
            .setContentText("'$target' 버튼을 누르려고 해요")
            .setStyle(
                NotificationCompat.BigTextStyle().bigText(
                    "화면에서 '$target'(이)라는 요소를 찾아 누르려고 해요. 결제·송금·삭제처럼 되돌리기 " +
                        "어려운 동작일 수 있어 먼저 확인해요. 1분 안에 응답이 없으면 실행하지 않아요."
                )
            )
            .addAction(0, "승인", confirmPendingIntent(true))
            .addAction(0, "취소", confirmPendingIntent(false))
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setCategory(NotificationCompat.CATEGORY_STATUS)
            .build()

        postIfAllowed(context, notificationId, notification)
    }

    /**
     * Shown when the OS refused to start the background service for a scheduled task (almost
     * always because "Alarms & reminders" wasn't granted, so the alarm fired inexact and
     * starting a foreground service from it isn't allowed). Tapping it jumps straight to the
     * settings screen that grants it, so the next run actually works.
     */
    fun showStartupFailure(context: Context, taskId: Long) {
        ensureChannel(context)
        val settingsIntent = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            Intent(Settings.ACTION_REQUEST_SCHEDULE_EXACT_ALARM, Uri.parse("package:${context.packageName}"))
        } else {
            Intent(context, MainActivity::class.java).apply { flags = Intent.FLAG_ACTIVITY_NEW_TASK }
        }
        val pendingIntent = PendingIntent.getActivity(
            context,
            taskId.hashCode(),
            settingsIntent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val notification = NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(R.drawable.outline_alarm_24)
            .setContentTitle("예약 작업 실행 실패")
            .setContentText("'알람 및 리마인더' 권한이 꺼져 있어요. 눌러서 허용해 주세요.")
            .setStyle(
                NotificationCompat.BigTextStyle()
                    .bigText("'알람 및 리마인더' 권한이 꺼져 있어서 예약 작업을 실행하지 못했어요. 눌러서 설정에서 허용해 주세요.")
            )
            .setContentIntent(pendingIntent)
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .build()

        postIfAllowed(context, taskId.hashCode(), notification)
    }

    private fun postIfAllowed(context: Context, id: Int, notification: android.app.Notification) {
        val hasPostPermission = Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU ||
            ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS) ==
                PackageManager.PERMISSION_GRANTED
        if (hasPostPermission) {
            NotificationManagerCompat.from(context).notify(id, notification)
        }
    }

    /** Dismisses a notification by id, e.g. the approval card once the user has responded. */
    fun cancel(context: Context, id: Int) {
        NotificationManagerCompat.from(context).cancel(id)
    }
}
