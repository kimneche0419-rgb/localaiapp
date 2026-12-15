package com.example.llama.schedule

import android.app.AlarmManager
import android.app.TimePickerDialog
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.provider.Settings
import android.view.View
import android.widget.CheckBox
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.example.llama.R
import com.google.android.material.floatingactionbutton.FloatingActionButton
import com.google.android.material.textfield.TextInputEditText
import kotlinx.coroutines.launch
import java.util.Calendar

/** Lists, adds, enables/disables and deletes [ScheduledTask]s. Also surfaces the three
 * permission/power gaps that silently stop scheduled tasks from running or notifying:
 * exact-alarm, notification, and battery-optimization exemption. */
class ScheduledTasksActivity : AppCompatActivity() {

    private lateinit var tasksRv: RecyclerView
    private lateinit var emptyHint: TextView
    private lateinit var alarmBanner: View
    private lateinit var notificationBanner: View
    private lateinit var batteryBanner: View
    private val tasks = mutableListOf<ScheduledTask>()
    private lateinit var adapter: ScheduledTaskAdapter

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_scheduled_tasks)

        tasksRv = findViewById(R.id.tasks)
        emptyHint = findViewById(R.id.empty_hint)
        alarmBanner = findViewById(R.id.permission_banner)
        notificationBanner = findViewById(R.id.notification_banner)
        batteryBanner = findViewById(R.id.battery_banner)
        tasksRv.layoutManager = LinearLayoutManager(this)
        adapter = ScheduledTaskAdapter(tasks, ::handleToggle, ::handleDelete)
        tasksRv.adapter = adapter

        findViewById<FloatingActionButton>(R.id.fab_add).setOnClickListener { showAddTaskFlow() }
        findViewById<View>(R.id.permission_fix_button).setOnClickListener { openExactAlarmSettings() }
        findViewById<View>(R.id.notification_fix_button).setOnClickListener { openNotificationSettings() }
        findViewById<View>(R.id.battery_fix_button).setOnClickListener { openBatteryOptimizationSettings() }
        findViewById<View>(R.id.test_now_button).setOnClickListener { testNow() }

        loadTasks()
    }

    override fun onResume() {
        super.onResume()
        updatePermissionBanners()
    }

    private fun updatePermissionBanners() {
        val needsExactAlarm = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            !(getSystemService(AlarmManager::class.java)).canScheduleExactAlarms()
        alarmBanner.visibility = if (needsExactAlarm) View.VISIBLE else View.GONE

        val needsNotification = Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(this, android.Manifest.permission.POST_NOTIFICATIONS) !=
                android.content.pm.PackageManager.PERMISSION_GRANTED
        notificationBanner.visibility = if (needsNotification) View.VISIBLE else View.GONE

        val powerManager = getSystemService(PowerManager::class.java)
        val needsBatteryExemption = !powerManager.isIgnoringBatteryOptimizations(packageName)
        batteryBanner.visibility = if (needsBatteryExemption) View.VISIBLE else View.GONE
    }

    private fun openExactAlarmSettings() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            startActivity(
                Intent(Settings.ACTION_REQUEST_SCHEDULE_EXACT_ALARM, Uri.parse("package:$packageName"))
            )
        }
    }

    private fun openNotificationSettings() {
        val intent = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS)
                .putExtra(Settings.EXTRA_APP_PACKAGE, packageName)
        } else {
            Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:$packageName"))
        }
        startActivity(intent)
    }

    private fun openBatteryOptimizationSettings() {
        startActivity(
            Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName"))
        )
    }

    /** Runs the first scheduled task right now, bypassing AlarmManager entirely, so the user can
     * verify the inference + notification pipeline works without waiting for (or being blocked
     * by) alarm timing/permissions. */
    private fun testNow() {
        val task = tasks.firstOrNull()
        if (task == null) {
            Toast.makeText(this, "먼저 ➕로 예약 작업을 하나 추가해 주세요", Toast.LENGTH_SHORT).show()
            return
        }
        val serviceIntent = Intent(this, ScheduledTaskService::class.java).apply {
            putExtra(AlarmReceiver.EXTRA_TASK_ID, task.id)
        }
        ContextCompat.startForegroundService(this, serviceIntent)
        Toast.makeText(this, "'${task.prompt}' 지금 실행할게요. 잠시 후 알림을 확인하세요.", Toast.LENGTH_SHORT).show()
    }

    private fun loadTasks() {
        lifecycleScope.launch {
            val loaded = ScheduledTaskStore.load(this@ScheduledTasksActivity)
            tasks.clear()
            tasks.addAll(loaded.sortedBy { it.hour * 60 + it.minute })
            adapter.notifyDataSetChanged()
            emptyHint.visibility = if (tasks.isEmpty()) View.VISIBLE else View.GONE
        }
    }

    private fun handleToggle(task: ScheduledTask, enabled: Boolean) {
        val updated = task.copy(enabled = enabled)
        lifecycleScope.launch {
            ScheduledTaskStore.update(this@ScheduledTasksActivity, updated)
        }
        if (enabled) {
            AlarmScheduler.schedule(this, updated)
        } else {
            AlarmScheduler.cancel(this, updated.id)
        }
        val index = tasks.indexOfFirst { it.id == task.id }
        if (index != -1) tasks[index] = updated
    }

    private fun handleDelete(task: ScheduledTask) {
        AlarmScheduler.cancel(this, task.id)
        lifecycleScope.launch {
            ScheduledTaskStore.remove(this@ScheduledTasksActivity, task.id)
        }
        tasks.removeAll { it.id == task.id }
        adapter.notifyDataSetChanged()
        emptyHint.visibility = if (tasks.isEmpty()) View.VISIBLE else View.GONE
    }

    private fun showAddTaskFlow() {
        val now = Calendar.getInstance()
        TimePickerDialog(
            this,
            { _, hour, minute -> showPromptDialog(hour, minute) },
            now.get(Calendar.HOUR_OF_DAY),
            now.get(Calendar.MINUTE),
            true
        ).show()
    }

    private fun showPromptDialog(hour: Int, minute: Int) {
        val view = layoutInflater.inflate(R.layout.dialog_add_task, null)
        val promptEt = view.findViewById<TextInputEditText>(R.id.dialog_prompt)
        val repeatCb = view.findViewById<CheckBox>(R.id.dialog_repeat_daily)

        AlertDialog.Builder(this)
            .setTitle("%02d:%02d 예약".format(hour, minute))
            .setView(view)
            .setPositiveButton("저장") { _, _ ->
                val prompt = promptEt.text?.toString()?.trim().orEmpty()
                if (prompt.isEmpty()) return@setPositiveButton
                val task = ScheduledTask(
                    id = System.currentTimeMillis(),
                    prompt = prompt,
                    hour = hour,
                    minute = minute,
                    repeatDaily = repeatCb.isChecked,
                    enabled = true
                )
                lifecycleScope.launch {
                    ScheduledTaskStore.add(this@ScheduledTasksActivity, task)
                }
                AlarmScheduler.schedule(this, task)
                tasks.add(task)
                tasks.sortBy { it.hour * 60 + it.minute }
                adapter.notifyDataSetChanged()
                emptyHint.visibility = View.GONE
            }
            .setNegativeButton("취소", null)
            .show()
    }
}
