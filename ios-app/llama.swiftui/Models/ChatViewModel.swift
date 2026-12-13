import Foundation

@MainActor
final class ChatViewModel: ObservableObject {
    @Published var messages: [ChatMessage] = []
    @Published var isModelReady = false
    @Published var statusText = "모델 다운로드 준비 중..."
    @Published var isBusy = false

    private var llamaContext: LlamaContext?
    private let systemPrompt = "You are a helpful assistant. Answer in Korean unless asked otherwise."
    private let maxNewTokens: Int32 = 1024
    private let contextBudget: Int32 = 8192 // must stay <= LlamaContext's ctx_params.n_ctx

    init() {
        messages = ChatHistory.load()
        Task { await initializeDefaultModel() }
    }

    /// Downloads (if needed) and loads the app's recommended default model
    /// (Qwen2.5-1.5B-Instruct Q4_K_M) so the user can start chatting without picking a file first.
    private func initializeDefaultModel() async {
        statusText = "기본 모델(\(DefaultModel.filename)) 다운로드 중..."
        do {
            let modelURL = try await DefaultModel.ensureDownloaded { [weak self] downloaded, total in
                Task { @MainActor in
                    guard let self else { return }
                    let mb = downloaded / (1024 * 1024)
                    if let total, total > 0 {
                        let percent = Int(downloaded * 100 / total)
                        let totalMb = total / (1024 * 1024)
                        self.statusText = "모델 다운로드 중... \(percent)% (\(mb)MB/\(totalMb)MB)"
                    } else {
                        self.statusText = "모델 다운로드 중... \(mb)MB"
                    }
                }
            }
            statusText = "모델 로딩 중..."
            let path = modelURL.path
            llamaContext = try await Task.detached { try LlamaContext.create_context(path: path) }.value
            isModelReady = true
            statusText = "모델 준비됨: \(DefaultModel.filename)"
        } catch {
            statusText = "기본 모델 다운로드 실패: \(error.localizedDescription)"
        }
    }

    func sendMessage(_ text: String) {
        let userMessage = text.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !userMessage.isEmpty, let llamaContext, isModelReady, !isBusy else { return }

        messages.append(ChatMessage(content: userMessage, isUser: true))
        let assistantMessage = ChatMessage(content: "", isUser: false)
        messages.append(assistantMessage)
        ChatHistory.save(messages)

        isBusy = true
        Task {
            let intent = WebInfo.detectIntent(userMessage)
            let augmentedMessages = messages.dropLast() // exclude the empty assistant placeholder
            var transcript = Array(augmentedMessages)

            let promptForModel: String
            switch intent {
            case .weather(let location):
                let info = await WebInfo.fetchWeather(location)
                promptForModel = WebInfo.buildAugmentedPrompt(userMessage: userMessage, info: info)
            case .search(let query):
                let info = await WebInfo.fetchSearch(query)
                promptForModel = WebInfo.buildAugmentedPrompt(userMessage: userMessage, info: info)
            case nil:
                promptForModel = userMessage
            }
            // Swap the last (raw) user turn for the web-info-augmented one when sending to the
            // model, while the chat UI keeps showing what the user actually typed.
            if !transcript.isEmpty {
                transcript[transcript.count - 1] = ChatMessage(content: promptForModel, isUser: true)
            }

            await llamaContext.clear()
            await llamaContext.set_n_len(min(contextBudget - 64, maxNewTokens))
            await llamaContext.completion_init(text: promptFor(transcript))

            var accumulated = ""
            while await !llamaContext.is_done {
                let piece = await llamaContext.completion_loop()
                accumulated += piece
                updateLastAssistantMessage(accumulated)
            }

            ChatHistory.save(messages)
            isBusy = false
        }
    }

    private func promptFor(_ transcript: [ChatMessage]) -> String {
        var text = "<|im_start|>system\n\(systemPrompt)<|im_end|>\n"
        for message in transcript {
            let role = message.isUser ? "user" : "assistant"
            text += "<|im_start|>\(role)\n\(message.content)<|im_end|>\n"
        }
        text += "<|im_start|>assistant\n"
        return text
    }

    private func updateLastAssistantMessage(_ content: String) {
        guard let lastIndex = messages.indices.last, !messages[lastIndex].isUser else { return }
        messages[lastIndex].content = content
    }
}
