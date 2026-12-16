package com.example.llama.screen

import android.content.Intent
import android.os.Bundle
import android.provider.Settings
import android.widget.Button
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import com.example.llama.R
import com.google.android.material.textfield.TextInputEditText

/** Explains the accessibility permission, links to the settings screen to grant it, and lets
 * the user try the read/tap/type actions directly before relying on chat commands. */
class ScreenControlActivity : AppCompatActivity() {

    private lateinit var statusText: TextView
    private lateinit var readResult: TextView
    private lateinit var tapTarget: TextInputEditText
    private lateinit var typeText: TextInputEditText

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_screen_control)

        statusText = findViewById(R.id.status_text)
        readResult = findViewById(R.id.read_result)
        tapTarget = findViewById(R.id.tap_target)
        typeText = findViewById(R.id.type_text)

        findViewById<Button>(R.id.open_settings_button).setOnClickListener {
            startActivity(Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS))
        }
        // Every accessibility-service call below walks a live AccessibilityNodeInfo tree, which
        // throws IllegalStateException per the Android API contract the instant the underlying
        // window/view goes away mid-call (app backgrounding, a dialog closing, rotation) -- a
        // routine occurrence here specifically, since this screen's whole purpose is testing
        // these actions while switching between apps/screens. runCatching keeps that from
        // crashing the app; same safety net ScreenActionService already has via its outer try/catch.
        findViewById<Button>(R.id.read_screen_button).setOnClickListener {
            readResult.text = runCatching { AiAccessibilityService.instance?.dumpScreenText() }
                .getOrNull() ?: "접근성 서비스가 꺼져 있어요."
        }
        findViewById<Button>(R.id.tap_button).setOnClickListener {
            val target = tapTarget.text?.toString()?.trim().orEmpty()
            if (target.isEmpty()) return@setOnClickListener
            val ok = runCatching { AiAccessibilityService.instance?.tapOnText(target) }.getOrNull() ?: false
            toast(if (ok) "'$target' 탭했어요" else "'$target'를 찾지 못했어요")
        }
        findViewById<Button>(R.id.type_button).setOnClickListener {
            val text = typeText.text?.toString().orEmpty()
            if (text.isEmpty()) return@setOnClickListener
            val ok = runCatching { AiAccessibilityService.instance?.typeText(text) }.getOrNull() ?: false
            toast(if (ok) "입력했어요" else "포커스된 입력칸을 찾지 못했어요")
        }
    }

    override fun onResume() {
        super.onResume()
        statusText.text = if (AiAccessibilityService.isEnabled()) {
            "접근성 서비스: 켜짐 ✅"
        } else {
            "접근성 서비스: 꺼짐 — 아래 버튼으로 켜주세요"
        }
    }

    private fun toast(message: String) = Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
}
