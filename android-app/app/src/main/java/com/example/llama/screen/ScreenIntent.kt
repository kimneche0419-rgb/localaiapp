package com.example.llama.screen

/** Detects chat messages that are really screen-control commands, not questions for the model. */
object ScreenIntent {
    sealed class Action {
        object Read : Action()
        data class Tap(val target: String) : Action()
        data class Type(val text: String) : Action()
    }

    private val readPhrases = listOf("화면 읽어줘", "화면 캡처", "화면 보여줘", "지금 화면 뭐야", "화면 알려줘")
    private val tapSuffixes = listOf("눌러줘", "탭해줘", "클릭해줘")
    private val typeSuffixes = listOf("라고 입력해줘", "라고 입력", "입력해줘")

    fun detect(message: String): Action? {
        val trimmed = message.trim()

        if (readPhrases.any { trimmed.contains(it) }) {
            return Action.Read
        }

        tapSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { suffix ->
            val target = trimmed.removeSuffix(suffix).trim()
            if (target.isNotEmpty()) return Action.Tap(target)
        }

        typeSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { suffix ->
            val text = trimmed.removeSuffix(suffix).trim()
            if (text.isNotEmpty()) return Action.Type(text)
        }

        return null
    }
}
