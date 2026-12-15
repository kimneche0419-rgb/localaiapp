package com.example.llama

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.View
import android.widget.EditText
import android.widget.ImageButton
import android.widget.PopupMenu
import android.widget.TextView
import android.widget.Toast
import androidx.activity.addCallback
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.arm.aichat.AiChat
import com.arm.aichat.InferenceEngine
import com.arm.aichat.gguf.GgufMetadata
import com.arm.aichat.gguf.GgufMetadataReader
import com.arm.aichat.isModelLoaded
import com.example.llama.schedule.AlarmScheduler
import com.example.llama.schedule.ScheduledTasksActivity
import com.example.llama.screen.AiAccessibilityService
import com.example.llama.screen.ScreenControlActivity
import com.example.llama.screen.ScreenIntent
import com.google.android.material.floatingactionbutton.FloatingActionButton
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.onCompletion
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.io.FileOutputStream
import java.io.InputStream
import java.util.UUID

class MainActivity : AppCompatActivity() {

    // Android views
    private lateinit var ggufTv: TextView
    private lateinit var messagesRv: RecyclerView
    private lateinit var userInputEt: EditText
    private lateinit var userActionFab: FloatingActionButton
    private lateinit var attachmentIndicator: TextView

    // Arm AI Chat inference engine
    private lateinit var engine: InferenceEngine
    private var generationJob: Job? = null

    // Conversation state
    private var isModelReady = false
    private var currentConversationId: String = ""
    private val messages = mutableListOf<Message>()
    private val lastAssistantMsg = StringBuilder()
    private val messageAdapter = MessageAdapter(messages)

    // Pending "+" attachment, cleared after it's sent once
    private var pendingAttachmentName: String? = null
    private var pendingAttachmentText: String? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContentView(R.layout.activity_main)
        // View model boilerplate and state management is out of this basic sample's scope
        onBackPressedDispatcher.addCallback { Log.w(TAG, "Ignore back press for simplicity") }

        // Find views
        ggufTv = findViewById(R.id.gguf)
        messagesRv = findViewById(R.id.messages)
        messagesRv.layoutManager = LinearLayoutManager(this).apply { stackFromEnd = true }
        messagesRv.adapter = messageAdapter
        userInputEt = findViewById(R.id.user_input)
        userActionFab = findViewById(R.id.fab)
        attachmentIndicator = findViewById(R.id.attachment_indicator)
        findViewById<ImageButton>(R.id.schedule_button).setOnClickListener {
            startActivity(Intent(this, ScheduledTasksActivity::class.java))
        }
        findViewById<ImageButton>(R.id.conversation_list_button).setOnClickListener {
            conversationPicker.launch(Intent(this, ConversationsActivity::class.java))
        }
        findViewById<ImageButton>(R.id.new_chat_button).setOnClickListener {
            lifecycleScope.launch {
                val created = ConversationStore.create(applicationContext)
                switchToConversation(created.id, emptyList())
            }
        }
        findViewById<ImageButton>(R.id.screen_control_button).setOnClickListener {
            startActivity(Intent(this, ScreenControlActivity::class.java))
        }
        findViewById<ImageButton>(R.id.plus_button).setOnClickListener { showPlusMenu(it) }

        // Android 13+ requires runtime consent to post notifications (used by scheduled tasks)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            notificationPermission.launch(Manifest.permission.POST_NOTIFICATIONS)
        }

        // Re-arm any scheduled tasks (cheap no-op if there are none or they're already armed)
        lifecycleScope.launch(Dispatchers.IO) { AlarmScheduler.rescheduleAll(applicationContext) }

        // Resume the most recently active conversation (or create one if this is a first launch)
        lifecycleScope.launch(Dispatchers.Main) {
            val active = ConversationStore.getOrCreateActive(applicationContext)
            val saved = ConversationStore.loadMessages(applicationContext, active.id)
            switchToConversation(active.id, saved)
        }

        // Arm AI Chat initialization, then auto-download + load the user's active model
        lifecycleScope.launch(Dispatchers.Default) {
            engine = AiChat.getInferenceEngine(applicationContext)
            initializeActiveModel()
        }

        // Upon CTA button tapped
        userActionFab.setOnClickListener {
            if (isModelReady) {
                // If model is ready, validate input and send to engine
                handleUserInput()
            } else {
                // Otherwise, prompt user to select a different GGUF file manually
                getContent.launch(arrayOf("*/*"))
            }
        }
    }

    override fun onResume() {
        super.onResume()
        if (::engine.isInitialized) {
            // Pick up a model switch made from ModelsActivity while this screen was paused.
            val nowReady = engine.state.value.isModelLoaded
            if (nowReady != isModelReady) {
                isModelReady = nowReady
                userInputEt.isEnabled = nowReady
                userActionFab.isEnabled = true
                if (nowReady) {
                    userInputEt.hint = "메시지를 입력하세요!"
                    ggufTv.visibility = View.GONE
                    userActionFab.setImageResource(R.drawable.outline_send_24)
                }
            }
        }
    }

    private fun showPlusMenu(anchor: View) {
        val menu = PopupMenu(this, anchor)
        menu.menu.add(0, 1, 0, "파일 첨부")
        val crawlingOn = AppPreferences.isWebCrawlingEnabled(this)
        menu.menu.add(0, 2, 0, if (crawlingOn) "웹 크롤링 끄기 (현재 켜짐)" else "웹 크롤링 켜기 (현재 꺼짐)")
        menu.menu.add(0, 3, 0, "모델 목록")
        val styleOn = AppPreferences.getStyleProfile(this).isNotBlank()
        menu.menu.add(0, 4, 0, if (styleOn) "답변 스타일 설정 (적용 중)" else "답변 스타일 설정")
        menu.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                1 -> attachmentPicker.launch(arrayOf("*/*"))
                2 -> {
                    AppPreferences.setWebCrawlingEnabled(this, !crawlingOn)
                    Toast.makeText(
                        this,
                        if (!crawlingOn) "웹 크롤링을 켰어요" else "웹 크롤링을 껐어요",
                        Toast.LENGTH_SHORT
                    ).show()
                }
                3 -> startActivity(Intent(this, ModelsActivity::class.java))
                4 -> showStyleProfileDialog()
            }
            true
        }
        menu.show()
    }

    /** Lets the user describe how replies should sound (tone, length, emoji use, etc.).
     * Saved text is prepended as instruction context on every prompt from then on: this is
     * in-context style steering (no model weights change), which is the only kind of
     * "fine-tuning" that's actually feasible to run live on a phone. */
    private fun showStyleProfileDialog() {
        val input = android.widget.EditText(this).apply {
            setText(AppPreferences.getStyleProfile(this@MainActivity))
            hint = "예: 반말로, 이모지 섞어서, 3줄 이내로 짧게 답해줘"
            minLines = 4
            gravity = android.view.Gravity.TOP
            setPadding(32, 24, 32, 24)
        }
        AlertDialog.Builder(this)
            .setTitle("답변 스타일 설정")
            .setMessage("원하는 말투/스타일을 적어두면 모든 답변에 적용돼요. 비워두면 끔.")
            .setView(input)
            .setPositiveButton("저장") { _, _ ->
                AppPreferences.setStyleProfile(this, input.text.toString().trim())
                Toast.makeText(this, "스타일을 저장했어요", Toast.LENGTH_SHORT).show()
            }
            .setNegativeButton("취소", null)
            .show()
    }

    private val attachmentPicker = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri -> uri?.let { handleAttachment(it) } }

    /** Reads a text-like file's content to ground the next prompt with; binary files are just
     * noted by name since this is a text-only model. */
    private fun handleAttachment(uri: Uri) {
        lifecycleScope.launch(Dispatchers.IO) {
            val name = queryFileName(uri) ?: uri.lastPathSegment ?: "파일"
            val text = runCatching {
                contentResolver.openInputStream(uri)?.use { input ->
                    val bytes = input.readBytes()
                    val decoded = String(bytes, Charsets.UTF_8)
                    // Heuristic: if decoding produced a lot of replacement chars, treat as binary.
                    val isLikelyText = decoded.count { it == '\uFFFD' } < decoded.length / 20
                    if (isLikelyText) decoded.take(ATTACHMENT_MAX_CHARS) else null
                }
            }.getOrNull()

            withContext(Dispatchers.Main) {
                pendingAttachmentName = name
                pendingAttachmentText = text
                attachmentIndicator.visibility = View.VISIBLE
                attachmentIndicator.text = if (text != null) {
                    "📎 $name 첨부됨 (다음 메시지에 내용 포함)"
                } else {
                    "📎 $name 첨부됨 (텍스트로 읽을 수 없어 파일명만 참고)"
                }
            }
        }
    }

    private fun queryFileName(uri: Uri): String? = runCatching {
        contentResolver.query(uri, null, null, null, null)?.use { cursor ->
            val nameIndex = cursor.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME)
            if (nameIndex >= 0 && cursor.moveToFirst()) cursor.getString(nameIndex) else null
        }
    }.getOrNull()

    private val conversationPicker = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        val id = result.data?.getStringExtra(ConversationsActivity.EXTRA_CONVERSATION_ID) ?: return@registerForActivityResult
        if (id == currentConversationId) return@registerForActivityResult
        lifecycleScope.launch {
            val saved = ConversationStore.loadMessages(applicationContext, id)
            switchToConversation(id, saved)
        }
    }

    /** Swaps the on-screen chat for another conversation's transcript (or a fresh/empty one). */
    private fun switchToConversation(conversationId: String, messagesToShow: List<Message>) {
        generationJob?.cancel()
        currentConversationId = conversationId
        lastAssistantMsg.clear()
        val previousSize = messages.size
        messages.clear()
        if (previousSize > 0) messageAdapter.notifyItemRangeRemoved(0, previousSize)
        if (messagesToShow.isNotEmpty()) {
            messages.addAll(messagesToShow)
            messageAdapter.notifyItemRangeInserted(0, messagesToShow.size)
            messagesRv.scrollToPosition(messages.size - 1)
        }
    }

    private val notificationPermission = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { /* no-op: notifications just won't show if denied */ }

    /**
     * Downloads (if needed) and loads the user's active model (see [AppPreferences],
     * [ModelCatalog]) so chatting works without picking a file first.
     */
    private suspend fun initializeActiveModel() {
        val model = ModelCatalog.find(AppPreferences.getActiveModelId(this))
        withContext(Dispatchers.Main) {
            userActionFab.isEnabled = false
            userInputEt.hint = "모델 다운로드 준비 중..."
            ggufTv.visibility = android.view.View.VISIBLE
            ggufTv.text = "${model.displayName} 다운로드 중..."
        }
        runCatching {
            val modelFile = ModelDownloader.ensureDownloaded(ensureModelsDirectory(), model) { downloaded, total ->
                val mb = downloaded / (1024 * 1024)
                val label = if (total > 0) {
                    val percent = (downloaded * 100 / total).toInt()
                    val totalMb = total / (1024 * 1024)
                    "${model.displayName} 다운로드 중... $percent% (${mb}MB/${totalMb}MB)"
                } else {
                    "${model.displayName} 다운로드 중... ${mb}MB"
                }
                lifecycleScope.launch(Dispatchers.Main) {
                    userInputEt.hint = label
                    ggufTv.text = label
                }
            }
            loadModel(model.filename, modelFile)
        }.onSuccess {
            withContext(Dispatchers.Main) {
                isModelReady = true
                ggufTv.visibility = android.view.View.GONE // status no longer needed, give chat the space back
                userInputEt.hint = "메시지를 입력하세요!"
                userInputEt.isEnabled = true
                userActionFab.setImageResource(R.drawable.outline_send_24)
                userActionFab.isEnabled = true
            }
        }.onFailure { e ->
            Log.e(TAG, "Active model init failed", e)
            withContext(Dispatchers.Main) {
                ggufTv.visibility = android.view.View.VISIBLE
                ggufTv.text = "${model.displayName} 다운로드 실패: ${e.message}\n직접 gguf 파일을 선택해 주세요."
                userInputEt.hint = "gguf 파일을 선택해 주세요"
                userActionFab.isEnabled = true
            }
        }
    }

    private val getContent = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        Log.i(TAG, "Selected file uri:\n $uri")
        uri?.let { handleSelectedModel(it) }
    }

    /**
     * Handles the file Uri from [getContent] result
     */
    private fun handleSelectedModel(uri: Uri) {
        userActionFab.isEnabled = false
        userInputEt.hint = "Parsing GGUF..."
        ggufTv.visibility = android.view.View.VISIBLE
        ggufTv.text = "Parsing metadata from selected file \n$uri"

        lifecycleScope.launch(Dispatchers.IO) {
            // Parse GGUF metadata
            Log.i(TAG, "Parsing GGUF metadata...")
            contentResolver.openInputStream(uri)?.use {
                GgufMetadataReader.create().readStructuredMetadata(it)
            }?.let { metadata ->
                // Update UI to show GGUF metadata to user
                Log.i(TAG, "GGUF parsed: \n$metadata")
                withContext(Dispatchers.Main) {
                    ggufTv.text = metadata.toString()
                }

                // Ensure the model file is available
                val modelName = metadata.filename() + FILE_EXTENSION_GGUF
                contentResolver.openInputStream(uri)?.use { input ->
                    ensureModelFile(modelName, input)
                }?.let { modelFile ->
                    loadModel(modelName, modelFile)

                    withContext(Dispatchers.Main) {
                        isModelReady = true
                        userInputEt.hint = "Type and send a message!"
                        userInputEt.isEnabled = true
                        userActionFab.setImageResource(R.drawable.outline_send_24)
                        userActionFab.isEnabled = true
                    }
                }
            }
        }
    }

    /**
     * Prepare the model file within app's private storage
     */
    private suspend fun ensureModelFile(modelName: String, input: InputStream) =
        withContext(Dispatchers.IO) {
            File(ensureModelsDirectory(), modelName).also { file ->
                // Copy the file into local storage if not yet done
                if (!file.exists()) {
                    Log.i(TAG, "Start copying file to $modelName")
                    withContext(Dispatchers.Main) {
                        userInputEt.hint = "Copying file..."
                    }

                    FileOutputStream(file).use { input.copyTo(it) }
                    Log.i(TAG, "Finished copying file to $modelName")
                } else {
                    Log.i(TAG, "File already exists $modelName")
                }
            }
        }

    /**
     * Load the model file from the app private storage
     */
    private suspend fun loadModel(modelName: String, modelFile: File) =
        withContext(Dispatchers.IO) {
            Log.i(TAG, "Loading model $modelName")
            withContext(Dispatchers.Main) {
                userInputEt.hint = "Loading model..."
            }
            engine.loadModel(modelFile.path)
        }

    /**
     * Validate and send the user message into [InferenceEngine]
     */
    private fun handleUserInput() {
        userInputEt.text.toString().also { userMsg ->
            if (userMsg.isEmpty()) {
                Toast.makeText(this, "Input message is empty!", Toast.LENGTH_SHORT).show()
            } else {
                userInputEt.text = null
                userInputEt.isEnabled = false
                userActionFab.isEnabled = false
                val conversationIdAtSend = currentConversationId
                val attachmentNameAtSend = pendingAttachmentName
                val attachmentTextAtSend = pendingAttachmentText
                pendingAttachmentName = null
                pendingAttachmentText = null
                attachmentIndicator.visibility = View.GONE

                // Update message states
                messages.add(Message(UUID.randomUUID().toString(), userMsg, true))
                lastAssistantMsg.clear()
                messages.add(Message(UUID.randomUUID().toString(), lastAssistantMsg.toString(), false))
                lifecycleScope.launch(Dispatchers.IO) { ConversationStore.saveMessages(applicationContext, conversationIdAtSend, messages) }

                generationJob = lifecycleScope.launch(Dispatchers.Default) {
                    val screenAction = ScreenIntent.detect(userMsg)
                    if (screenAction != null) {
                        // AiChat itself is the foreground app right now (the user just tapped
                        // send in it), so the accessibility service would otherwise read/tap/type
                        // on AiChat's own UI instead of whatever app the user actually means.
                        // Give them a few seconds to switch to the target app first.
                        for (secondsLeft in SCREEN_ACTION_DELAY_SECONDS downTo 1) {
                            withContext(Dispatchers.Main) {
                                replaceLastAssistantMessage("⏳ ${secondsLeft}초 안에 원하는 화면으로 전환해 주세요...")
                            }
                            delay(1000)
                        }
                    }
                    if (screenAction is ScreenIntent.Action.Tap || screenAction is ScreenIntent.Action.Type) {
                        val confirmation = performScreenAction(screenAction)
                        withContext(Dispatchers.Main) {
                            replaceLastAssistantMessage(confirmation)
                            userInputEt.isEnabled = true
                            userActionFab.isEnabled = true
                        }
                        ConversationStore.saveMessages(applicationContext, conversationIdAtSend, messages)
                        return@launch
                    }

                    var prompt = when {
                        screenAction is ScreenIntent.Action.Read -> {
                            val dump = AiAccessibilityService.instance?.dumpScreenText()
                                ?: "(접근성 서비스가 꺼져 있어서 화면을 읽을 수 없음)"
                            WebInfo.buildAugmentedPrompt(userMsg, dump)
                        }
                        AppPreferences.isWebCrawlingEnabled(this@MainActivity) -> when (val intent = WebInfo.detectIntent(userMsg)) {
                            is WebInfo.Intent.Weather ->
                                WebInfo.buildAugmentedPrompt(userMsg, WebInfo.fetchWeather(intent.location))
                            is WebInfo.Intent.Search ->
                                WebInfo.buildAugmentedPrompt(userMsg, WebInfo.fetchSearch(intent.query))
                            null -> userMsg
                        }
                        else -> userMsg
                    }
                    if (attachmentTextAtSend != null) {
                        prompt = "다음은 첨부 파일 '$attachmentNameAtSend'의 내용이야:\n$attachmentTextAtSend\n\n$prompt"
                    }
                    val style = AppPreferences.getStyleProfile(this@MainActivity)
                    if (style.isNotBlank()) {
                        prompt = "다음 스타일/말투를 지켜서 답해줘: \"$style\"\n\n$prompt"
                    }
                    engine.sendUserPrompt(prompt)
                        .onCompletion {
                            ConversationStore.saveMessages(applicationContext, conversationIdAtSend, messages)
                            withContext(Dispatchers.Main) {
                                userInputEt.isEnabled = true
                                userActionFab.isEnabled = true
                            }
                        }.collect { token ->
                            withContext(Dispatchers.Main) {
                                val messageCount = messages.size
                                check(messageCount > 0 && !messages[messageCount - 1].isUser)

                                messages.removeAt(messageCount - 1).copy(
                                    content = lastAssistantMsg.append(token).toString()
                                ).let { messages.add(it) }

                                messageAdapter.notifyItemChanged(messages.size - 1)
                            }
                        }
                }
            }
        }
    }

    /** Performs a tap/type screen command directly (no model call) and returns a confirmation message. */
    private fun performScreenAction(action: ScreenIntent.Action): String {
        val service = AiAccessibilityService.instance
            ?: return "접근성 서비스가 꺼져 있어서 화면을 조작할 수 없어요. 상단 화면 제어 아이콘에서 켜주세요."
        return when (action) {
            is ScreenIntent.Action.Tap ->
                if (service.tapOnText(action.target)) "'${action.target}' 눌렀어요."
                else "'${action.target}'를 화면에서 찾지 못했어요."
            is ScreenIntent.Action.Type ->
                if (service.typeText(action.text)) "'${action.text}' 입력했어요."
                else "포커스된 입력칸을 찾지 못했어요. 먼저 입력칸을 탭해 주세요."
            ScreenIntent.Action.Read -> "" // handled via the model path, not here
        }
    }

    private fun replaceLastAssistantMessage(content: String) {
        val messageCount = messages.size
        check(messageCount > 0 && !messages[messageCount - 1].isUser)
        messages.removeAt(messageCount - 1).copy(content = content).let { messages.add(it) }
        messageAdapter.notifyItemChanged(messages.size - 1)
    }

    /**
     * Run a benchmark with the model file
     */
    @Deprecated("This benchmark doesn't accurately indicate GUI performance expected by app developers")
    private suspend fun runBenchmark(modelName: String, modelFile: File) =
        withContext(Dispatchers.Default) {
            Log.i(TAG, "Starts benchmarking $modelName")
            withContext(Dispatchers.Main) {
                userInputEt.hint = "Running benchmark..."
            }
            engine.bench(
                pp=BENCH_PROMPT_PROCESSING_TOKENS,
                tg=BENCH_TOKEN_GENERATION_TOKENS,
                pl=BENCH_SEQUENCE,
                nr=BENCH_REPETITION
            ).let { result ->
                messages.add(Message(UUID.randomUUID().toString(), result, false))
                withContext(Dispatchers.Main) {
                    messageAdapter.notifyItemChanged(messages.size - 1)
                }
            }
        }

    /**
     * Create the `models` directory if not exist.
     */
    private fun ensureModelsDirectory() =
        File(filesDir, DIRECTORY_MODELS).also {
            if (it.exists() && !it.isDirectory) { it.delete() }
            if (!it.exists()) { it.mkdir() }
        }

    override fun onStop() {
        generationJob?.cancel()
        super.onStop()
    }

    override fun onDestroy() {
        engine.destroy()
        super.onDestroy()
    }

    companion object {
        private val TAG = MainActivity::class.java.simpleName

        private const val SCREEN_ACTION_DELAY_SECONDS = 3
        private const val DIRECTORY_MODELS = "models"
        private const val FILE_EXTENSION_GGUF = ".gguf"
        private const val ATTACHMENT_MAX_CHARS = 6000

        private const val BENCH_PROMPT_PROCESSING_TOKENS = 512
        private const val BENCH_TOKEN_GENERATION_TOKENS = 128
        private const val BENCH_SEQUENCE = 1
        private const val BENCH_REPETITION = 3
    }
}

fun GgufMetadata.filename() = when {
    basic.name != null -> {
        basic.name?.let { name ->
            basic.sizeLabel?.let { size ->
                "$name-$size"
            } ?: name
        }
    }
    architecture?.architecture != null -> {
        architecture?.architecture?.let { arch ->
            basic.uuid?.let { uuid ->
                "$arch-$uuid"
            } ?: "$arch-${System.currentTimeMillis()}"
        }
    }
    else -> {
        "model-${System.currentTimeMillis().toHexString()}"
    }
}
