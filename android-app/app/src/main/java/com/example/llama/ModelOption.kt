package com.example.llama

/** One entry in the on-device model catalog (see [ModelCatalog]).
 *
 * [mmprojFilename] is set only for vision-capable entries: the paired multimodal-projector
 * ("mmproj") GGUF that must be downloaded and loaded alongside the main model to enable image
 * prompts (see [FileAccess] for the unrelated local-file feature, not to be confused with this).
 * Null for every plain text-only entry -- existing catalog rows are unaffected.
 */
data class ModelOption(
    val id: String,
    val displayName: String,
    val sizeLabel: String,
    val description: String,
    val hfRepo: String,
    val filename: String,
    val mmprojFilename: String? = null
) {
    val downloadUrl: String
        get() = "https://huggingface.co/$hfRepo/resolve/main/$filename?download=true"

    val supportsVision: Boolean
        get() = mmprojFilename != null

    val mmprojDownloadUrl: String?
        get() = mmprojFilename?.let { "https://huggingface.co/$hfRepo/resolve/main/$it?download=true" }
}
