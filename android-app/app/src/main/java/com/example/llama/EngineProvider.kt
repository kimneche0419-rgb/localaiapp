package com.example.llama

import android.content.Context
import com.arm.aichat.AiChat
import com.arm.aichat.InferenceEngine
import com.arm.aichat.isModelLoaded
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.io.File

/**
 * Gets the (singleton) [InferenceEngine] with the user's active model loaded (see
 * [AppPreferences], [ModelCatalog]), downloading it first if needed. Shared by [MainActivity]
 * (foreground, reports progress) and [com.example.llama.schedule.ScheduledTaskService]
 * (background, runs a scheduled task even if the app was fully killed and no model is loaded yet).
 */
object EngineProvider {
    private val mutex = Mutex()

    suspend fun getReadyEngine(
        context: Context,
        onProgress: ((downloaded: Long, total: Long) -> Unit)? = null
    ): InferenceEngine = mutex.withLock {
        val engine = AiChat.getInferenceEngine(context.applicationContext)
        if (!engine.state.value.isModelLoaded) {
            val model = ModelCatalog.find(AppPreferences.getActiveModelId(context))
            val modelsDir = File(context.filesDir, "models").apply { if (!exists()) mkdir() }
            val modelFile = ModelDownloader.ensureDownloaded(modelsDir, model) { downloaded, total ->
                onProgress?.invoke(downloaded, total)
            }
            engine.loadModel(modelFile.path)
            if (model.supportsVision) {
                val mmprojFile = ModelDownloader.ensureMmprojDownloaded(modelsDir, model) { downloaded, total ->
                    onProgress?.invoke(downloaded, total)
                }
                engine.loadMmproj(mmprojFile.path)
            }
        }
        engine
    }
}
