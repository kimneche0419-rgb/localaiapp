import SwiftUI

struct ChatView: View {
    @StateObject private var viewModel = ChatViewModel()
    @State private var inputText = ""
    @FocusState private var inputFocused: Bool

    var body: some View {
        VStack(spacing: 0) {
            if !viewModel.isModelReady {
                Text(viewModel.statusText)
                    .font(.footnote)
                    .foregroundColor(.secondary)
                    .padding(8)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }

            ScrollViewReader { proxy in
                ScrollView {
                    LazyVStack(alignment: .leading, spacing: 8) {
                        ForEach(viewModel.messages) { message in
                            MessageBubble(message: message)
                                .id(message.id)
                        }
                    }
                    .padding(.horizontal, 12)
                    .padding(.vertical, 8)
                }
                .onChange(of: viewModel.messages.count) { _, _ in
                    if let lastId = viewModel.messages.last?.id {
                        withAnimation {
                            proxy.scrollTo(lastId, anchor: .bottom)
                        }
                    }
                }
            }

            Divider()

            HStack(spacing: 8) {
                TextField(
                    viewModel.isModelReady ? "메시지를 입력하세요!" : "모델 준비 중...",
                    text: $inputText,
                    axis: .vertical
                )
                .textFieldStyle(.roundedBorder)
                .disabled(!viewModel.isModelReady || viewModel.isBusy)
                .focused($inputFocused)
                .lineLimit(1...4)

                Button {
                    let text = inputText
                    inputText = ""
                    viewModel.sendMessage(text)
                } label: {
                    Image(systemName: "paperplane.fill")
                }
                .disabled(!viewModel.isModelReady || viewModel.isBusy || inputText.trimmingCharacters(in: .whitespaces).isEmpty)
            }
            .padding(8)
        }
        .navigationTitle("AiChat")
    }
}

private struct MessageBubble: View {
    let message: ChatMessage

    var body: some View {
        HStack {
            if message.isUser { Spacer(minLength: 40) }
            Text(message.content)
                .padding(10)
                .background(message.isUser ? Color.accentColor.opacity(0.85) : Color.gray.opacity(0.2))
                .foregroundColor(message.isUser ? .white : .primary)
                .clipShape(RoundedRectangle(cornerRadius: 14))
            if !message.isUser { Spacer(minLength: 40) }
        }
    }
}

#Preview {
    NavigationStack {
        ChatView()
    }
}
