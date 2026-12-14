package com.example.llama.schedule

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log
import androidx.core.content.ContextCompat
import com.example.llama.NotificationHelper

/** Fired by [android.app.AlarmManager] at a [ScheduledTask]'s time; hands off to the service
 * that does the actual (potentially slow) model inference. */
class AlarmReceiver : BroadcastReceiver() {
    companion object {
        const val EXTRA_TASK_ID = "task_id"
        private const val TAG = "AlarmReceiver"
    }

    override fun onReceive(context: Context, intent: Intent) {
        val taskId = intent.getLongExtra(EXTRA_TASK_ID, -1L)
        if (taskId == -1L) return

        val serviceIntent = Intent(context, ScheduledTaskService::class.java).apply {
            putExtra(EXTRA_TASK_ID, taskId)
        }
        try {
            ContextCompat.startForegroundService(context, serviceIntent)
        } catch (e: Exception) {
            // Most likely android.app.ForegroundServiceStartNotAllowedException (API 31+): the OS
            // refused a background foreground-service start, which silently drops the whole task
            // if we don't handle it. Typically means SCHEDULE_EXACT_ALARM wasn't granted, so this
            // alarm fired as an inexact one, which isn't an allowed FGS-start exemption.
            Log.e(TAG, "Could not start ScheduledTaskService for task $taskId", e)
            NotificationHelper.showStartupFailure(context.applicationContext, taskId)
        }
    }
}
