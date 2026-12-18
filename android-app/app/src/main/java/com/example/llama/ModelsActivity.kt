package com.example.llama

import android.os.Bundle
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.arm.aichat.AiChat
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import java.io.File

/** Download or switch between [ModelCatalog] entries. */
class ModelsActivity : AppCompatActivity() {

    private lateinit var modelsDir: File
    private var downloadingId: String? = null
    private var progressLabel: String = ""
    private lateinit var adapter: ModelAdapter

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_models)

        modelsDir = File(filesDir, "models").apply { if (!exists()) mkdir() }

        val recyclerView = findViewById<RecyclerView>(R.id.models)
        recyclerView.layoutManager = LinearLayoutManager(this)
        adapter = ModelAdapter(
            models = ModelCatalog.models,
            modelsDir = modelsDir,
            activeModelId = { AppPreferences.getActiveModelId(this) },
            downloadingId = { downloadingId },
            progressLabel = { progressLabel },
            onDownload = ::startDownload,
            onSwitch = ::switchTo
        )
        recyclerView.adapter = adapter
    }

    private fun startDownload(model: ModelOption) {
        if (downloadingId != null) return
        downloadingId = model.id
        progressLabel = "다운로드 중..."
        adapter.notifyDataSetChanged()

        lifecycleScope.launch {
            runCatching {
                ModelDownloader.ensureDownloaded(modelsDir, model) { downloaded, total ->
                    val mb = downloaded / (1024 * 1024)
                    progressLabel = if (total > 0) {
                        val percent = (downloaded * 100 / total).toInt()
                        "$percent% (${mb}MB/${total / (1024 * 1024)}MB)"
                    } else {
                        "${mb}MB"
                    }
                    runOnUiThread { adapter.notifyDataSetChanged() }
                }
                if (model.supportsVision) {
                    ModelDownloader.ensureMmprojDownloaded(modelsDir, model) { downloaded, total ->
                        val mb = downloaded / (1024 * 1024)
                        progressLabel = if (total > 0) {
                            val percent = (downloaded * 100 / total).toInt()
                            "이미지 인식기 $percent% (${mb}MB/${total / (1024 * 1024)}MB)"
                        } else {
                            "이미지 인식기 ${mb}MB"
                        }
                        runOnUiThread { adapter.notifyDataSetChanged() }
                    }
                }
            }.onFailure { e ->
                Toast.makeText(this@ModelsActivity, "다운로드 실패: ${e.message}", Toast.LENGTH_LONG).show()
            }
            downloadingId = null
            adapter.notifyDataSetChanged()
        }
    }

    private fun switchTo(model: ModelOption) {
        Toast.makeText(this, "${model.displayName} 불러오는 중...", Toast.LENGTH_SHORT).show()
        lifecycleScope.launch(Dispatchers.Default) {
            runCatching {
                val engine = AiChat.getInferenceEngine(applicationContext)
                engine.loadModel(File(modelsDir, model.filename).path)
                if (model.supportsVision) {
                    engine.loadMmproj(File(modelsDir, model.mmprojFilename!!).path)
                }
            }.onSuccess {
                AppPreferences.setActiveModelId(this@ModelsActivity, model.id)
                runOnUiThread {
                    adapter.notifyDataSetChanged()
                    Toast.makeText(this@ModelsActivity, "${model.displayName}로 전환했어요", Toast.LENGTH_SHORT).show()
                }
            }.onFailure { e ->
                runOnUiThread {
                    Toast.makeText(this@ModelsActivity, "모델 전환 실패: ${e.message}", Toast.LENGTH_LONG).show()
                }
            }
        }
    }
}
