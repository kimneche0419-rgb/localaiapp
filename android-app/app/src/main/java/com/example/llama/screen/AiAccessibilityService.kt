package com.example.llama.screen

import android.accessibilityservice.AccessibilityService
import android.accessibilityservice.GestureDescription
import android.graphics.Path
import android.os.Bundle
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo

/**
 * Lets the app read the current screen's text and perform taps/text-entry on behalf of the user,
 * via Android's Accessibility API. Requires the user to manually enable it under
 * Settings > Accessibility (Android allows no programmatic grant for this permission level).
 *
 * This service does nothing on its own (no event-driven automation); it only acts when
 * [ScreenControlActivity] or a chat command explicitly calls one of the methods below.
 */
class AiAccessibilityService : AccessibilityService() {

    override fun onAccessibilityEvent(event: AccessibilityEvent?) {
        // Intentionally no-op: this service acts on direct request, not by reacting to every
        // screen event (which would be both wasteful and a much bigger behavioral surface).
    }

    override fun onInterrupt() {}

    override fun onServiceConnected() {
        super.onServiceConnected()
        instance = this
    }

    override fun onDestroy() {
        if (instance === this) instance = null
        super.onDestroy()
    }

    /** A readable dump of the visible text/controls in the current foreground app. */
    fun dumpScreenText(): String {
        val root = rootInActiveWindow ?: return "(화면 내용을 읽을 수 없음 — 접근성 권한을 확인해 주세요)"
        val lines = mutableListOf<String>()
        collect(root, lines)
        root.recycle()
        return if (lines.isEmpty()) "(화면에서 읽을 수 있는 텍스트가 없음)" else lines.joinToString("\n")
    }

    private fun collect(node: AccessibilityNodeInfo, out: MutableList<String>) {
        val label = node.text?.toString()?.trim()?.ifEmpty { null }
            ?: node.contentDescription?.toString()?.trim()?.ifEmpty { null }
        if (label != null) {
            out.add(if (node.isClickable) "[버튼] $label" else label)
        }
        for (i in 0 until node.childCount) {
            val child = node.getChild(i) ?: continue
            collect(child, out)
            child.recycle()
        }
    }

    /** Finds the first visible element whose text/description contains [target] and taps it. */
    fun tapOnText(target: String): Boolean {
        val root = rootInActiveWindow ?: return false
        val match = findNode(root, target)
        root.recycle()
        val node = match ?: return false
        val clickable = findClickableSelfOrAncestor(node)
        val performed = clickable?.performAction(AccessibilityNodeInfo.ACTION_CLICK) ?: false
        node.recycle()
        return performed
    }

    private fun findNode(node: AccessibilityNodeInfo, target: String): AccessibilityNodeInfo? {
        val text = node.text?.toString()
        val desc = node.contentDescription?.toString()
        if (text?.contains(target, ignoreCase = true) == true || desc?.contains(target, ignoreCase = true) == true) {
            return AccessibilityNodeInfo.obtain(node)
        }
        for (i in 0 until node.childCount) {
            val child = node.getChild(i) ?: continue
            val found = findNode(child, target)
            child.recycle()
            if (found != null) return found
        }
        return null
    }

    private fun findClickableSelfOrAncestor(node: AccessibilityNodeInfo): AccessibilityNodeInfo? {
        var current: AccessibilityNodeInfo? = node
        while (current != null) {
            if (current.isClickable) return current
            current = current.parent
        }
        return null
    }

    /** Taps at absolute screen coordinates via a synthetic gesture (works even on custom-drawn UI). */
    fun tapAt(x: Int, y: Int): Boolean {
        val path = Path().apply { moveTo(x.toFloat(), y.toFloat()) }
        val gesture = GestureDescription.Builder()
            .addStroke(GestureDescription.StrokeDescription(path, 0, 50))
            .build()
        return dispatchGesture(gesture, null, null)
    }

    /** Sets text on the currently focused editable field. */
    fun typeText(text: String): Boolean {
        val focused = rootInActiveWindow?.findFocus(AccessibilityNodeInfo.FOCUS_INPUT) ?: return false
        val args = Bundle().apply {
            putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, text)
        }
        val result = focused.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, args)
        focused.recycle()
        return result
    }

    /** Back/home/recents/notifications -- the same system-level actions a physical button or
     * gesture would trigger, available via [AccessibilityService.performGlobalAction] regardless
     * of which app is in the foreground. */
    fun performGlobal(type: ScreenIntent.GlobalActionType): Boolean {
        val action = when (type) {
            ScreenIntent.GlobalActionType.BACK -> GLOBAL_ACTION_BACK
            ScreenIntent.GlobalActionType.HOME -> GLOBAL_ACTION_HOME
            ScreenIntent.GlobalActionType.RECENTS -> GLOBAL_ACTION_RECENTS
            ScreenIntent.GlobalActionType.NOTIFICATIONS -> GLOBAL_ACTION_NOTIFICATIONS
        }
        return performGlobalAction(action)
    }

    /** Scrolls the first scrollable element found in the current foreground app. */
    fun scrollScreen(down: Boolean): Boolean {
        val root = rootInActiveWindow ?: return false
        val target = findScrollable(root)
        root.recycle()
        val node = target ?: return false
        val action = if (down) AccessibilityNodeInfo.ACTION_SCROLL_FORWARD else AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD
        val result = node.performAction(action)
        node.recycle()
        return result
    }

    private fun findScrollable(node: AccessibilityNodeInfo): AccessibilityNodeInfo? {
        if (node.isScrollable) return AccessibilityNodeInfo.obtain(node)
        for (i in 0 until node.childCount) {
            val child = node.getChild(i) ?: continue
            val found = findScrollable(child)
            child.recycle()
            if (found != null) return found
        }
        return null
    }

    companion object {
        var instance: AiAccessibilityService? = null
            private set

        fun isEnabled(): Boolean = instance != null
    }
}
