package com.example.llama.schedule

/**
 * A reminder-style task: ask the model [prompt] at [hour]:[minute] every day (or once).
 */
data class ScheduledTask(
    val id: Long,
    val prompt: String,
    val hour: Int,
    val minute: Int,
    val repeatDaily: Boolean,
    val enabled: Boolean = true
)
