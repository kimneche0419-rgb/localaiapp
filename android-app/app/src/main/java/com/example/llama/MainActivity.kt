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
import com.example.llama.screen.ScreenActionService
import com.example.llama.screen.ScreenControlActivity
import com.example.llama.screen.ScreenIntent
import com.google.android.material.floatingactionbutton.FloatingActionButton
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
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
    private var pendingImagePath: String? = null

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

        // Pick up messages a background service (ScreenActionService's screen-control commands,
        // ScheduledTaskService's scheduled runs) appended to this same conversation's file while
        // this Activity was paused -- e.g. the whole "switch away, let a screen command run,
        // switch back" flow. Without this, `messages` stays the stale in-memory list from before
        // the pause, and the next send() from here would call saveMessages() with that stale
        // list, silently *overwriting the file* and erasing whatever the background service wrote
        // -- a real data-loss bug, not just a display staleness one. onStop() below already
        // cancels any in-flight generationJob (and its onCompletion still runs the save
        // cooperatively), so by the time onResume runs there's no active stream this could race.
        if (currentConversationId.isNotBlank() && generationJob?.isActive != true) {
            lifecycleScope.launch {
                val onDisk = ConversationStore.loadMessages(applicationContext, currentConversationId)
                if (onDisk.size != messages.size || onDisk.lastOrNull()?.id != messages.lastOrNull()?.id) {
                    switchToConversation(currentConversationId, onDisk)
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
        val folderOn = FileAccess.hasWorkingFolder(this)
        menu.menu.add(0, 5, 0, if (folderOn) "파일 만들기/수정" else "파일 폴더 연결하기")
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
                5 -> showFileCreateDialog()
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

    /** The user picks exactly one folder (SAF directory tree) the AI is allowed to create/modify
     * files in from then on -- scoped file access, not whole-device storage access. Launching
     * the dialog is deferred until the folder grant completes, since the file dialog needs
     * [FileAccess.hasWorkingFolder] to be true. */
    private val folderPicker = registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { uri ->
        if (uri == null) return@registerForActivityResult
        contentResolver.takePersistableUriPermission(
            uri,
            Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        )
        AppPreferences.setWorkingFolderUri(this, uri.toString())
        Toast.makeText(this, "작업 폴더를 연결했어요", Toast.LENGTH_SHORT).show()
        showFileCreateDialog()
    }

    /**
     * Dialog to create or overwrite a file in the user-granted working folder, either with text
     * the user types directly or with text the model generates from a topic the user gives it.
     * No approval-card confirmation here (unlike sensitive screen taps): picking "파일 만들기/수정"
     * from the menu and filling in a filename is already a deliberate, explicit action, so an
     * extra confirmation step on top would just be friction without adding real safety.
     */
    private fun showFileCreateDialog() {
        if (!FileAccess.hasWorkingFolder(this)) {
            Toast.makeText(this, "먼저 파일을 저장할 폴더를 선택해 주세요", Toast.LENGTH_LONG).show()
            folderPicker.launch(null)
            return
        }

        val layout = android.widget.LinearLayout(this).apply {
            orientation = android.widget.LinearLayout.VERTICAL
            setPadding(48, 24, 48, 0)
        }
        val fileNameInput = android.widget.EditText(this).apply {
            hint = "파일명 (예: memo.txt)"
        }
        val modeGroup = android.widget.RadioGroup(this).apply { orientation = android.widget.LinearLayout.HORIZONTAL }
        val directRadio = android.widget.RadioButton(this).apply {
            text = "직접 입력"; isChecked = true; id = android.view.View.generateViewId()
        }
        val aiRadio = android.widget.RadioButton(this).apply { text = "AI가 작성"; id = android.view.View.generateViewId() }
        modeGroup.addView(directRadio)
        modeGroup.addView(aiRadio)
        val contentInput = android.widget.EditText(this).apply {
            hint = "직접 입력 모드: 이 내용 그대로 저장\nAI가 작성 모드: 이 내용을 주제로 AI가 작성"
            minLines = 4
            gravity = android.view.Gravity.TOP
        }
        layout.addView(fileNameInput)
        layout.addView(modeGroup)
        layout.addView(contentInput)

        AlertDialog.Builder(this)
            .setTitle("파일 만들기/수정")
            .setView(layout)
            .setPositiveButton("저장") { _, _ ->
                val fileName = fileNameInput.text.toString().trim()
                val text = contentInput.text.toString()
                if (fileName.isEmpty()) {
                    Toast.makeText(this, "파일명을 입력해 주세요", Toast.LENGTH_SHORT).show()
                    return@setPositiveButton
                }
                if (aiRadio.isChecked) {
                    writeFileWithAiGeneratedContent(fileName, text)
                } else {
                    reportFileWriteResult(FileAccess.writeFile(this, fileName, text))
                }
            }
            .setNegativeButton("취소", null)
            .show()
    }

    /** AI-authored file write: generates content from [topic] with the loaded model, then saves
     * it, then logs the request+result into chat history the same way screen actions do -- this
     * path is the AI actually deciding file content, unlike the direct-input path above, so it
     * gets the same activity-log treatment as other AI-initiated actions for transparency. */
    private fun writeFileWithAiGeneratedContent(fileName: String, topic: String) {
        if (!isModelReady) {
            Toast.makeText(this, "모델이 아직 준비되지 않았어요", Toast.LENGTH_SHORT).show()
            return
        }
        val userMsg = "'$fileName' 파일에 쓸 내용 작성 요청: $topic"
        Toast.makeText(this, "AI가 '$fileName' 내용을 작성하고 있어요...", Toast.LENGTH_SHORT).show()
        lifecycleScope.launch(Dispatchers.Default) {
            val generated = StringBuilder()
            runCatching {
                engine.sendUserPrompt(topic.ifBlank { "'$fileName' 파일에 어울리는 내용을 간단히 작성해줘" })
                    .collect { token -> generated.append(token) }
            }
            val content = generated.toString().ifBlank { "(생성된 내용 없음)" }
            val writeResult = FileAccess.writeFile(this@MainActivity, fileName, content)
            withContext(Dispatchers.Main) { reportFileWriteResult(writeResult) }

            val resultMsg = describeFileWriteResult(writeResult)
            val conversation = ConversationStore.getOrCreateActive(this@MainActivity)
            val history = ConversationStore.loadMessages(this@MainActivity, conversation.id).toMutableList()
            history.add(Message(UUID.randomUUID().toString(), userMsg, true))
            history.add(Message(UUID.randomUUID().toString(), "$resultMsg\n\n$content", false))
            ConversationStore.saveMessages(this@MainActivity, conversation.id, history)
        }
    }

    private fun reportFileWriteResult(result: FileAccess.WriteResult) {
        Toast.makeText(this, describeFileWriteResult(result), Toast.LENGTH_LONG).show()
    }

    private fun describeFileWriteResult(result: FileAccess.WriteResult): String = when (result) {
        is FileAccess.WriteResult.Success -> "'${result.fileName}' 저장했어요 (${result.bytesWritten} bytes)"
        FileAccess.WriteResult.NoFolderGranted -> "작업 폴더가 연결되지 않았어요."
        is FileAccess.WriteResult.Error -> "저장 실패: ${result.message}"
    }

    private val attachmentPicker = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri -> uri?.let { handleAttachment(it) } }

    /** Reads a text-like file's content to ground the next prompt with; image files are kept
     * (not text-extracted) and sent to a vision-capable model instead -- see
     * [handleImageAttachment]. Other binary files are just noted by name since there's no way to
     * ground a plain-text-only model with them. */
    private fun handleAttachment(uri: Uri) {
        val mimeType = contentResolver.getType(uri)
        if (mimeType?.startsWith("image/") == true) {
            handleImageAttachment(uri)
            return
        }
        lifecycleScope.launch(Dispatchers.IO) {
            val name = queryFileName(uri) ?: uri.lastPathSegment ?: "파일"
            val text = runCatching {
                contentResolver.openInputStream(uri)?.use { input ->
                    // Bounded read, not readBytes(): the file picker accepts any mime type with
                    // no size limit, so a multi-hundred-MB/GB pick (video misidentified as a
                    // document, a large log dump, etc.) used to allocate a full-file-sized
                    // ByteArray plus a second full-size String before the ATTACHMENT_MAX_CHARS
                    // cap was ever applied -- a realistic OOM crash. 4 bytes/char is UTF-8's
                    // worst case, so this is always enough to fill ATTACHMENT_MAX_CHARS chars.
                    val bytes = input.readNBytes(ATTACHMENT_MAX_CHARS * 4)
                    val decoded = String(bytes, Charsets.UTF_8)
                    // Heuristic: if decoding produced a lot of replacement chars, treat as binary.
                    val isLikelyText = decoded.count { it == '\uFFFD' } < decoded.length / 20
                    if (isLikelyText) decoded.take(ATTACHMENT_MAX_CHARS) else null
                }
            }.getOrNull()

            withContext(Dispatchers.Main) {
                pendingAttachmentName = name
                pendingAttachmentText = text
                pendingImagePath = null // mutually exclusive with an image attachment
                attachmentIndicator.visibility = View.VISIBLE
                attachmentIndicator.text = if (text != null) {
                    // Commercial phone agents keep passwords/card numbers out of the chat entirely
                    // (a secure vault the AI never sees the value of). This app has no such vault,
                    // and the model does run fully on-device either way, but attaching a password
                    // or card number here is still never needed for any feature of this app, so a
                    // plain heuristic warning (not a block -- that'd be overreach for a false
                    // positive) nudges the user the same way, without silently sending it along.
                    val warning = if (looksLikeSensitiveContent(text)) " ⚠️ 비밀번호/카드번호로 보이는 내용이 있어요" else ""
                    "📎 $name 첨부됨 (다음 메시지에 내용 포함)$warning"
                } else {
                    "📎 $name 첨부됨 (텍스트로 읽을 수 없어 파일명만 참고)"
                }
            }
        }
    }

    /** The native vision pipeline (libmtmd) needs a real file path, not a `content://` URI, so
     * the picked image is copied into the app's cache dir first. Requires [InferenceEngine.
     * visionReady] (a vision model's mmproj actually loaded, not just that the *catalog entry*
     * claims to support vision -- the download could have failed, or the user could still be on
     * a text-only model) -- otherwise this nudges the user to switch models instead of silently
     * discarding the image the way every other binary attachment already does. */
    private fun handleImageAttachment(uri: Uri) {
        if (!engine.visionReady) {
            pendingAttachmentName = null
            pendingAttachmentText = null
            pendingImagePath = null
            attachmentIndicator.visibility = View.VISIBLE
            attachmentIndicator.text = "🖼️ 이미지를 분석하려면 모델 목록에서 이미지 분석 모델로 전환해 주세요"
            return
        }
        lifecycleScope.launch(Dispatchers.IO) {
            val copied = runCatching {
                val dest = File(cacheDir, "attachment_${System.currentTimeMillis()}.img")
                contentResolver.openInputStream(uri)?.use { input ->
                    dest.outputStream().use { output ->
                        // Bounded copy for the same reason the text-attachment path above is
                        // bounded: an unexpectedly huge "image" pick (a mislabeled video, etc.)
                        // shouldn't be able to fill the cache dir or stall the UI indefinitely.
                        val limited = input.readNBytes(MAX_IMAGE_ATTACHMENT_BYTES)
                        output.write(limited)
                    }
                }
                dest
            }.getOrNull()

            withContext(Dispatchers.Main) {
                pendingAttachmentName = null
                pendingAttachmentText = null
                pendingImagePath = copied?.path
                attachmentIndicator.visibility = View.VISIBLE
                attachmentIndicator.text = if (copied != null) {
                    "🖼️ 이미지 첨부됨 (다음 메시지와 함께 분석)"
                } else {
                    "이미지를 읽지 못했어요"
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

    /**
     * Rough heuristic, not a scanner: a 13-19 digit run (card-number length, with optional
     * spaces/dashes as typically formatted) or a password/PIN/CVC-style keyword followed closely
     * by a value. False positives are fine here (it only changes a warning string); false
     * negatives are expected too -- this is a nudge, not a guarantee.
     */
    private fun looksLikeSensitiveContent(text: String): Boolean {
        val cardNumberLike = Regex("""\b(?:\d[ -]?){13,19}\b""")
        val secretKeywordNearValue = Regex(
            """(?i)(비밀번호|패스워드|password|pin\s?번호|cvc|cvv)\s*[:=]?\s*\S{3,}"""
        )
        return cardNumberLike.containsMatchIn(text) || secretKeywordNearValue.containsMatchIn(text)
    }

    private val conversationPicker = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        val id = result.data?.getStringExtra(ConversationsActivity.EXTRA_CONVERSATION_ID)
        if (id != null && id != currentConversationId) {
            lifecycleScope.launch {
                val saved = ConversationStore.loadMessages(applicationContext, id)
                switchToConversation(id, saved)
            }
            return@registerForActivityResult
        }
        // No explicit pick -- most commonly the user deleted some conversations in the list
        // screen and just pressed back. Nothing else detects that the *currently open*
        // conversation was one of the deleted ones: saveMessages() would otherwise happily
        // recreate its JSON file on the very next send, silently resurrecting it as a file the
        // conversation list (its index) no longer references -- an invisible, ever-growing leak.
        lifecycleScope.launch {
            val stillExists = ConversationStore.list(applicationContext).any { it.id == currentConversationId }
            if (!stillExists) {
                val active = ConversationStore.getOrCreateActive(applicationContext)
                val saved = ConversationStore.loadMessages(applicationContext, active.id)
                switchToConversation(active.id, saved)
            }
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
            if (model.supportsVision) {
                val mmprojFile = ModelDownloader.ensureMmprojDownloaded(ensureModelsDirectory(), model) { downloaded, total ->
                    val mb = downloaded / (1024 * 1024)
                    val label = if (total > 0) {
                        val percent = (downloaded * 100 / total).toInt()
                        "${model.displayName} 이미지 인식기 다운로드 중... $percent% (${mb}MB/${total / (1024 * 1024)}MB)"
                    } else {
                        "${model.displayName} 이미지 인식기 다운로드 중... ${mb}MB"
                    }
                    lifecycleScope.launch(Dispatchers.Main) {
                        userInputEt.hint = label
                        ggufTv.text = label
                    }
                }
                engine.loadMmproj(mmprojFile.path)
            }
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
            runCatching {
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
            }.onFailure { e ->
                // A bad/corrupt/unsupported-architecture GGUF file used to crash the app here
                // (loadModel threw uncaught); surface it instead and let the user pick again.
                Log.e(TAG, "Failed to load selected GGUF file: $uri", e)
                withContext(Dispatchers.Main) {
                    Toast.makeText(this@MainActivity, "모델 로드 실패: ${e.message}", Toast.LENGTH_LONG).show()
                    ggufTv.text = "모델 로드 실패: ${e.message}"
                    userInputEt.hint = "gguf 파일을 선택해 주세요"
                    userActionFab.isEnabled = true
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
                return@also
            }

            val screenAction = ScreenIntent.detect(userMsg)
            if (screenAction != null) {
                // Routed entirely through ScreenActionService, *not* this Activity's coroutine:
                // the whole point of the countdown below is for the user to leave AiChat, and once
                // they do, AiChat has no visible Activity and no foreground service, so Android can
                // starve a plain lifecycleScope coroutine of CPU indefinitely (confirmed via thread
                // dump -- it parks with zero runnable work on every dispatcher thread and never
                // completes, even for actions that never call the model). The service gets the same
                // elevated scheduling priority ScheduledTaskService already relies on for this.
                userInputEt.text = null
                val actionType = when (screenAction) {
                    is ScreenIntent.Action.Tap -> ScreenActionService.ACTION_TAP
                    is ScreenIntent.Action.Type -> ScreenActionService.ACTION_TYPE
                    ScreenIntent.Action.Read -> ScreenActionService.ACTION_READ
                    is ScreenIntent.Action.OpenApp -> ScreenActionService.ACTION_OPEN_APP
                    is ScreenIntent.Action.Global -> ScreenActionService.ACTION_GLOBAL
                    is ScreenIntent.Action.Scroll -> ScreenActionService.ACTION_SCROLL
                }
                val payload = when (screenAction) {
                    is ScreenIntent.Action.Tap -> screenAction.target
                    is ScreenIntent.Action.Type -> screenAction.text
                    ScreenIntent.Action.Read -> userMsg
                    is ScreenIntent.Action.OpenApp -> screenAction.appName
                    is ScreenIntent.Action.Global -> screenAction.type.name
                    is ScreenIntent.Action.Scroll -> if (screenAction.down) "down" else "up"
                }
                Toast.makeText(
                    this,
                    "⏳ ${SCREEN_ACTION_DELAY_SECONDS}초 안에 원하는 화면으로 전환해 주세요. 완료되면 알림으로 알려드릴게요.",
                    Toast.LENGTH_LONG
                ).show()
                // Start the service immediately (it owns the countdown delay internally, via its
                // own foreground-prioritized coroutine) rather than delaying here first: a delay
                // on this Activity-scoped coroutine would hit the exact same starvation risk this
                // whole redesign exists to avoid, right as the user switches away.
                val intent = Intent(this@MainActivity, ScreenActionService::class.java).apply {
                    putExtra(ScreenActionService.EXTRA_ACTION_TYPE, actionType)
                    putExtra(ScreenActionService.EXTRA_PAYLOAD, payload)
                    putExtra(ScreenActionService.EXTRA_DISPLAY_MESSAGE, userMsg)
                }
                ContextCompat.startForegroundService(this@MainActivity, intent)
                return@also
            }

            userInputEt.text = null
            userInputEt.isEnabled = false
            userActionFab.isEnabled = false
            val conversationIdAtSend = currentConversationId
            val attachmentNameAtSend = pendingAttachmentName
            val attachmentTextAtSend = pendingAttachmentText
            val imagePathAtSend = pendingImagePath
            pendingAttachmentName = null
            pendingAttachmentText = null
            pendingImagePath = null
            attachmentIndicator.visibility = View.GONE

            // Update message states
            messages.add(Message(UUID.randomUUID().toString(), userMsg, true, imagePath = imagePathAtSend))
            lastAssistantMsg.clear()
            messages.add(Message(UUID.randomUUID().toString(), lastAssistantMsg.toString(), false))
            // RecyclerView's backing list just grew by 2 -- announce it as an insert (not just
            // relying on the later notifyItemChanged() once the first token arrives), otherwise
            // the adapter's item-count bookkeeping is wrong for any layout pass that lands between
            // send and first token (scroll, rotation, predictive item animations).
            messageAdapter.notifyItemRangeInserted(messages.size - 2, 2)
            messagesRv.scrollToPosition(messages.size - 1)
            // Snapshot now (synchronously, before any suspension point) rather than passing the
            // live `messages` reference into the IO coroutine: switchToConversation() clears and
            // repopulates that same shared list on the Main thread, and if the user switches
            // conversations before this launch actually runs, saving the live list would write
            // the *new* conversation's content under this (old) conversationIdAtSend -- the exact
            // corruption the generation-completion path below is separately guarded against.
            val messagesSnapshotForSave = messages.toList()
            lifecycleScope.launch(Dispatchers.IO) {
                ConversationStore.saveMessages(applicationContext, conversationIdAtSend, messagesSnapshotForSave)
            }

            generationJob = lifecycleScope.launch(Dispatchers.Default) {
                    var prompt = when {
                        AppPreferences.isWebCrawlingEnabled(this@MainActivity) -> when (val intent = WebInfo.detectIntent(userMsg)) {
                            is WebInfo.Intent.Weather ->
                                WebInfo.buildAugmentedPrompt(userMsg, WebInfo.fetchWeather(intent.location))
                            is WebInfo.Intent.News ->
                                WebInfo.buildAugmentedPrompt(userMsg, WebInfo.fetchNews(intent.topic))
                            is WebInfo.Intent.Search ->
                                WebInfo.buildAugmentedPrompt(userMsg, WebInfo.fetchSearch(intent.query))
                            is WebInfo.Intent.Stock ->
                                WebInfo.buildAugmentedPrompt(userMsg, WebInfo.fetchStock(intent.symbol))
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
                    (if (imagePathAtSend != null) {
                        engine.sendUserPromptWithImage(prompt, imagePathAtSend)
                    } else {
                        engine.sendUserPrompt(prompt)
                    })
                        .onCompletion {
                            // Switching conversation mid-stream only cooperatively cancels this
                            // job (see switchToConversation): a continuation already dispatched to
                            // the Main looper when cancel() was called still runs to completion.
                            // Without this guard it would save the *new* (switched-to)
                            // conversation's `messages` list under the *old* conversationIdAtSend,
                            // corrupting that conversation's file on disk.
                            if (conversationIdAtSend == currentConversationId) {
                                ConversationStore.saveMessages(applicationContext, conversationIdAtSend, messages)
                            }
                            withContext(Dispatchers.Main) {
                                userInputEt.isEnabled = true
                                userActionFab.isEnabled = true
                            }
                        }.collect { token ->
                            withContext(Dispatchers.Main) {
                                // Same guard: skip mutating `messages`/the adapter once the user
                                // has switched to a different conversation, since `messages` now
                                // belongs to that other conversation, not this generation.
                                if (conversationIdAtSend != currentConversationId) return@withContext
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
        private const val MAX_IMAGE_ATTACHMENT_BYTES = 20 * 1024 * 1024 // 20MB, well above any phone-camera JPEG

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
