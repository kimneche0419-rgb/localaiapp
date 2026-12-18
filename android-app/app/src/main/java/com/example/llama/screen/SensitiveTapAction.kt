package com.example.llama.screen

/**
 * Broadcast contract between [com.example.llama.NotificationHelper]'s approval-card notification
 * action buttons and [ScreenActionService]'s confirmation wait. Kept as a standalone object (no
 * logic) so both sides can reference it without a package-cycle between `com.example.llama` and
 * `com.example.llama.screen`.
 */
object SensitiveTapAction {
    const val ACTION_CONFIRM = "com.example.llama.screen.CONFIRM_SENSITIVE_TAP"
    const val EXTRA_REQUEST_ID = "request_id"
    const val EXTRA_APPROVED = "approved"
    const val EXTRA_NOTIFICATION_ID = "notification_id"
}
