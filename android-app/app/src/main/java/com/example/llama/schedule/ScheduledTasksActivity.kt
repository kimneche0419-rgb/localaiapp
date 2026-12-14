package com.example.llama.schedule

import android.app.AlarmManager
import android.app.TimePickerDialog
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.view.View
import android.widget.CheckBox
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.example.llama.R
import com.google.android.material.floatingactionbutton.FloatingActionButton
import com.google.android.material.textfield.TextInputEditText
import kotlinx.coroutines.launch
import java.util.Calendar

/** Lists, adds, enables/disables and deletes [ScheduledTask]s. */
class ScheduledTasksActivity : AppCompatActivity() {

    private lateinit var tasksRv: RecyclerView
    private lateinit var emptyHint: TextView
    private lateinit var permissionBanner: View
    private val tasks = mutableListOf<ScheduledTask>()
    private lateinit var adapter: ScheduledTaskAdapter

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_scheduled_tasks)

        tasksRv = findViewById(R.id.tasks)
        emptyHint = findViewById(R.id.empty_hint)
        permissionBanner = findViewById(R.id.permission_banner)
        tasksRv.layoutManager = LinearLayoutManager(this)
        adapter = ScheduledTaskAdapter(tasks, ::handleToggle, ::handleDelete)
        tasksRv.adapter = adapter

        findViewById<FloatingActionButton>(R.id.fab_add).setOnClickListener { showAddTaskFlow() }
        findViewById<View>(R.id.permission_fix_button).setOnClickListener { openExactAlarmSettings() }

        loadTasks()
    }

    override fun onResume() {
        super.onResume()
        updatePermissionBanner()
    }

    private fun updatePermissionBanner() {
        val needsPermission = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            !(getSystemService(AlarmManager::class.java)).canScheduleExactAlarms()
        permissionBanner.visibility = if (needsPermission) View.VISIBLE else View.GONE
    }

    private fun openExactAlarmSettings() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            startActivity(
                Intent(Settings.ACTION_REQUEST_SCHEDULE_EXACT_ALARM, Uri.parse("package:$packageName"))
            )
        }
    }

    private fun loadTasks() {
        lifecycleScope.launch {
            val loaded = ScheduledTaskStore.load(this@ScheduledTasksActivity)
            tasks.clear()
            tasks.addAll(loaded.sortedBy { it.hour * 60 + it.minute })
            adapter.notifyDataSetChanged()
            emptyHint.visibility = if (tasks.isEmpty()) android.view.View.VISIBLE else android.view.View.GONE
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
        emptyHint.visibility = if (tasks.isEmpty()) android.view.View.VISIBLE else android.view.View.GONE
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
                emptyHint.visibility = android.view.View.GONE
            }
            .setNegativeButton("취소", null)
            .show()
    }
}
