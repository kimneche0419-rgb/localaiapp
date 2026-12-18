package com.example.llama.screen

/** Detects chat messages that are really screen-control commands, not questions for the model. */
object ScreenIntent {
    enum class GlobalActionType { BACK, HOME, RECENTS, NOTIFICATIONS }

    sealed class Action {
        object Read : Action()
        data class Tap(val target: String) : Action()
        data class Type(val text: String) : Action()
        data class OpenApp(val appName: String) : Action()
        data class Global(val type: GlobalActionType) : Action()
        data class Scroll(val down: Boolean) : Action()
    }

    private val readPhrases = listOf("화면 읽어줘", "화면 캡처", "화면 보여줘", "지금 화면 뭐야", "화면 알려줘")
    private val tapSuffixes = listOf("눌러줘", "탭해줘", "클릭해줘")
    private val typeSuffixes = listOf("라고 입력해줘", "라고 입력", "입력해줘")
    private val openAppSuffixes = listOf("열어줘", "실행해줘", "켜줘")
    private val globalPhrases = mapOf(
        "뒤로 가줘" to GlobalActionType.BACK,
        "뒤로가줘" to GlobalActionType.BACK,
        "홈으로 가줘" to GlobalActionType.HOME,
        "홈화면으로 가줘" to GlobalActionType.HOME,
        "최근 앱 보여줘" to GlobalActionType.RECENTS,
        "최근 앱 목록 보여줘" to GlobalActionType.RECENTS,
        "알림창 열어줘" to GlobalActionType.NOTIFICATIONS,
        "알림 열어줘" to GlobalActionType.NOTIFICATIONS
    )
    private val scrollDownSuffixes = listOf("아래로 스크롤해줘", "아래로 내려줘", "스크롤 내려줘")
    private val scrollUpSuffixes = listOf("위로 스크롤해줘", "위로 올려줘", "스크롤 올려줘")

    // Commercial phone-control agents (e.g. Pickle, Meta Muse) gate payment/money-transfer/
    // irreversible actions behind an explicit approval step -- showing the target, amount, and
    // date before tapping -- rather than auto-executing them, specifically because these actions
    // are hard or impossible to undo if the tap landed on the wrong element. This app has no
    // on-screen amount to show (it only knows the button's text label, not page context), so the
    // equivalent here is: pause and require an explicit approval tap before touching anything
    // whose label suggests money movement or an irreversible/binding action, instead of blindly
    // tapping after the countdown like every other screen command.
    private val sensitiveTapKeywords = listOf(
        "결제", "구매", "주문", "송금", "이체", "전송", "충전", "환불",
        "삭제", "탈퇴", "해지", "가입"
    )

    /** Whether a [Action.Tap] target looks like it triggers a payment/money-transfer/irreversible
     * action, and should be confirmed with the user before actually tapping it. */
    fun isSensitiveTapTarget(target: String): Boolean =
        sensitiveTapKeywords.any { target.contains(it) }

    fun detect(message: String): Action? {
        val trimmed = message.trim()

        // Anchored the same way tap/type are below (endsWith, not contains): a message that only
        // *references* one of these phrases mid-sentence -- e.g. "화면 읽어줘 라는 말이 자연스러워?" --
        // used to get misclassified as a screen-read command instead of reaching the model as an
        // ordinary chat question.
        if (readPhrases.any { trimmed.endsWith(it) }) {
            return Action.Read
        }

        // Checked before openAppSuffixes below: "알림 열어줘"/"알림창 열어줘" also end with the
        // generic "열어줘" suffix, so without this ordering they'd be misparsed as "open an app
        // named 알림/알림창" instead of opening the notification shade.
        globalPhrases.entries.firstOrNull { (phrase, _) -> trimmed.endsWith(phrase) }?.let { (_, type) ->
            return Action.Global(type)
        }

        scrollDownSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { return Action.Scroll(down = true) }
        scrollUpSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { return Action.Scroll(down = false) }

        tapSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { suffix ->
            val target = trimmed.removeSuffix(suffix).trim()
            if (target.isNotEmpty()) return Action.Tap(target)
        }

        typeSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { suffix ->
            val text = trimmed.removeSuffix(suffix).trim()
            if (text.isNotEmpty()) return Action.Type(text)
        }

        openAppSuffixes.firstOrNull { trimmed.endsWith(it) }?.let { suffix ->
            val appName = trimmed.removeSuffix(suffix).trim()
            if (appName.isNotEmpty()) return Action.OpenApp(appName)
        }

        return null
    }
}
