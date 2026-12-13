package com.example.llama.schedule

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import androidx.core.content.ContextCompat

/** Fired by [android.app.AlarmManager] at a [ScheduledTask]'s time; hands off to the service
 * that does the actual (potentially slow) model inference. */
class AlarmReceiver : BroadcastReceiver() {
    companion object {
        const val EXTRA_TASK_ID = "task_id"
    }

    override fun onReceive(context: Context, intent: Intent) {
        val taskId = intent.getLongExtra(EXTRA_TASK_ID, -1L)
        if (taskId == -1L) return

        val serviceIntent = Intent(context, ScheduledTaskService::class.java).apply {
            putExtra(EXTRA_TASK_ID, taskId)
        }
        ContextCompat.startForegroundService(context, serviceIntent)
    }
}
