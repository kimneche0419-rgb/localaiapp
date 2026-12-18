package com.example.llama

import android.content.Context

/** Small app-wide settings backed by SharedPreferences (active model, web crawling toggle,
 * user-defined reply style profile). */
object AppPreferences {
    private const val PREFS_NAME = "app_prefs"
    private const val KEY_ACTIVE_MODEL_ID = "active_model_id"
    private const val KEY_WEB_CRAWLING_ENABLED = "web_crawling_enabled"
    private const val KEY_STYLE_PROFILE = "style_profile"
    private const val KEY_WORKING_FOLDER_URI = "working_folder_uri"

    private fun prefs(context: Context) =
        context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    fun getActiveModelId(context: Context): String =
        prefs(context).getString(KEY_ACTIVE_MODEL_ID, ModelCatalog.DEFAULT_MODEL_ID) ?: ModelCatalog.DEFAULT_MODEL_ID

    fun setActiveModelId(context: Context, id: String) {
        prefs(context).edit().putString(KEY_ACTIVE_MODEL_ID, id).apply()
    }

    fun isWebCrawlingEnabled(context: Context): Boolean =
        prefs(context).getBoolean(KEY_WEB_CRAWLING_ENABLED, true)

    fun setWebCrawlingEnabled(context: Context, enabled: Boolean) {
        prefs(context).edit().putBoolean(KEY_WEB_CRAWLING_ENABLED, enabled).apply()
    }

    /** Free-text description of how replies should sound, e.g. "반말로, 이모지 많이, 3줄 이내로".
     * Empty string means no style steering. Applied as instruction context on every prompt
     * (this is in-context style steering, not weight fine-tuning). */
    fun getStyleProfile(context: Context): String =
        prefs(context).getString(KEY_STYLE_PROFILE, "") ?: ""

    fun setStyleProfile(context: Context, style: String) {
        prefs(context).edit().putString(KEY_STYLE_PROFILE, style).apply()
    }

    /** The user-granted folder (via SAF's OpenDocumentTree) the AI is allowed to create/modify
     * files in. Null means no folder has been granted yet -- the AI never gets broader
     * filesystem access than this one user-chosen directory. */
    fun getWorkingFolderUri(context: Context): String? =
        prefs(context).getString(KEY_WORKING_FOLDER_URI, null)

    fun setWorkingFolderUri(context: Context, uri: String) {
        prefs(context).edit().putString(KEY_WORKING_FOLDER_URI, uri).apply()
    }
}
