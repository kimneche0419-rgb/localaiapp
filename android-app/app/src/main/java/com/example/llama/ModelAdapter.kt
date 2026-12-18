package com.example.llama

import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import java.io.File

class ModelAdapter(
    private val models: List<ModelOption>,
    private val modelsDir: File,
    private val activeModelId: () -> String,
    private val downloadingId: () -> String?,
    private val progressLabel: () -> String,
    private val onDownload: (ModelOption) -> Unit,
    private val onSwitch: (ModelOption) -> Unit
) : RecyclerView.Adapter<ModelAdapter.ViewHolder>() {

    class ViewHolder(view: View) : RecyclerView.ViewHolder(view) {
        val name: TextView = view.findViewById(R.id.model_name)
        val description: TextView = view.findViewById(R.id.model_description)
        val status: TextView = view.findViewById(R.id.model_status)
        val action: Button = view.findViewById(R.id.model_action)
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): ViewHolder {
        val view = LayoutInflater.from(parent.context).inflate(R.layout.item_model, parent, false)
        return ViewHolder(view)
    }

    override fun onBindViewHolder(holder: ViewHolder, position: Int) {
        val model = models[position]
        val isDownloaded = File(modelsDir, model.filename).exists() &&
            (model.mmprojFilename == null || File(modelsDir, model.mmprojFilename).exists())
        val isActive = model.id == activeModelId()
        val isDownloadingThis = model.id == downloadingId()

        holder.name.text = "${model.displayName}  (${model.sizeLabel})"
        holder.description.text = model.description

        when {
            isDownloadingThis -> {
                holder.status.text = progressLabel()
                holder.action.text = "다운로드 중..."
                holder.action.isEnabled = false
                holder.action.setOnClickListener(null)
            }
            isActive -> {
                holder.status.text = "현재 사용 중"
                holder.action.text = "사용 중"
                holder.action.isEnabled = false
                holder.action.setOnClickListener(null)
            }
            isDownloaded -> {
                holder.status.text = "다운로드됨"
                holder.action.text = "사용하기"
                holder.action.isEnabled = true
                holder.action.setOnClickListener { onSwitch(model) }
            }
            else -> {
                holder.status.text = ""
                holder.action.text = "다운로드"
                holder.action.isEnabled = true
                holder.action.setOnClickListener { onDownload(model) }
            }
        }
    }

    override fun getItemCount(): Int = models.size
}
