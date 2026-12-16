package com.example.llama.schedule

import android.app.AlarmManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import android.util.Log
import java.util.Calendar

/** Schedules/cancels the OS alarms backing [ScheduledTask]s, via [AlarmReceiver]. */
object AlarmScheduler {
    private const val TAG = "AlarmScheduler"

    fun schedule(context: Context, task: ScheduledTask) {
        if (!task.enabled) return
        val alarmManager = context.getSystemService(Context.ALARM_SERVICE) as AlarmManager
        val triggerAtMillis = nextTriggerTime(task.hour, task.minute)
        val pendingIntent = pendingIntentFor(context, task.id)

        val canExact = Build.VERSION.SDK_INT < Build.VERSION_CODES.S || alarmManager.canScheduleExactAlarms()
        try {
            if (canExact) {
                alarmManager.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
            } else {
                // No exact-alarm permission granted: falls back to an inexact alarm, which the
                // OS may batch/delay by several minutes under Doze, instead of failing outright.
                alarmManager.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
            }
        } catch (e: SecurityException) {
            Log.w(TAG, "Could not schedule exact alarm for task ${task.id}, falling back", e)
            alarmManager.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
        }
    }

    fun cancel(context: Context, taskId: Long) {
        val alarmManager = context.getSystemService(Context.ALARM_SERVICE) as AlarmManager
        alarmManager.cancel(pendingIntentFor(context, taskId))
    }

    /**
     * Re-arms every enabled task (called after reboot and after a timezone/time change, both of
     * which clear/desync previously-armed alarms). A non-repeating task whose target time already
     * passed today is treated as missed rather than silently rescheduled for tomorrow -- e.g. the
     * device was off from 8-10am spanning a 9am one-shot reminder: deferring it to "tomorrow
     * 9am" would fire a reminder for the wrong day with no indication anything was missed, which
     * is worse than just not firing it. A daily task keeps rolling forward as normal.
     */
    suspend fun rescheduleAll(context: Context) {
        ScheduledTaskStore.load(context).filter { it.enabled }.forEach { task ->
            if (!task.repeatDaily && hasTimePassedToday(task.hour, task.minute)) {
                Log.i(TAG, "Task ${task.id} missed its one-shot trigger time, disabling instead of deferring a day")
                ScheduledTaskStore.update(context, task.copy(enabled = false))
            } else {
                schedule(context, task)
            }
        }
    }

    private fun hasTimePassedToday(hour: Int, minute: Int): Boolean {
        val now = Calendar.getInstance()
        val target = Calendar.getInstance().apply {
            set(Calendar.HOUR_OF_DAY, hour)
            set(Calendar.MINUTE, minute)
            set(Calendar.SECOND, 0)
            set(Calendar.MILLISECOND, 0)
        }
        return target.before(now)
    }

    private fun pendingIntentFor(context: Context, taskId: Long): PendingIntent {
        val intent = Intent(context, AlarmReceiver::class.java).apply {
            putExtra(AlarmReceiver.EXTRA_TASK_ID, taskId)
        }
        return PendingIntent.getBroadcast(
            context,
            taskId.hashCode(),
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
    }

    /** Next occurrence of [hour]:[minute] from now (today if still ahead, else tomorrow). */
    private fun nextTriggerTime(hour: Int, minute: Int): Long {
        val now = Calendar.getInstance()
        val target = Calendar.getInstance().apply {
            set(Calendar.HOUR_OF_DAY, hour)
            set(Calendar.MINUTE, minute)
            set(Calendar.SECOND, 0)
            set(Calendar.MILLISECOND, 0)
        }
        if (target.before(now)) {
            target.add(Calendar.DAY_OF_YEAR, 1)
        }
        return target.timeInMillis
    }
}
