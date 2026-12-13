package com.example.llama.schedule

import android.view.LayoutInflater
import android.view.ViewGroup
import android.widget.ImageButton
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.switchmaterial.SwitchMaterial
import com.example.llama.R

class ScheduledTaskAdapter(
    private val tasks: List<ScheduledTask>,
    private val onToggle: (ScheduledTask, Boolean) -> Unit,
    private val onDelete: (ScheduledTask) -> Unit
) : RecyclerView.Adapter<ScheduledTaskAdapter.ViewHolder>() {

    class ViewHolder(view: android.view.View) : RecyclerView.ViewHolder(view) {
        val time: TextView = view.findViewById(R.id.task_time)
        val prompt: TextView = view.findViewById(R.id.task_prompt)
        val enabled: SwitchMaterial = view.findViewById(R.id.task_enabled)
        val delete: ImageButton = view.findViewById(R.id.task_delete)
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): ViewHolder {
        val view = LayoutInflater.from(parent.context)
            .inflate(R.layout.item_scheduled_task, parent, false)
        return ViewHolder(view)
    }

    override fun onBindViewHolder(holder: ViewHolder, position: Int) {
        val task = tasks[position]
        val repeatLabel = if (task.repeatDaily) "매일" else "한 번"
        holder.time.text = "%02d:%02d · %s".format(task.hour, task.minute, repeatLabel)
        holder.prompt.text = task.prompt

        // Avoid the listener firing from `setChecked` while we bind.
        holder.enabled.setOnCheckedChangeListener(null)
        holder.enabled.isChecked = task.enabled
        holder.enabled.setOnCheckedChangeListener { _, isChecked -> onToggle(task, isChecked) }

        holder.delete.setOnClickListener { onDelete(task) }
    }

    override fun getItemCount(): Int = tasks.size
}
