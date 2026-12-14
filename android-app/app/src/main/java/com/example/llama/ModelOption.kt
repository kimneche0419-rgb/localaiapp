package com.example.llama

/** One entry in the on-device model catalog (see [ModelCatalog]). */
data class ModelOption(
    val id: String,
    val displayName: String,
    val sizeLabel: String,
    val description: String,
    val hfRepo: String,
    val filename: String
) {
    val downloadUrl: String
        get() = "https://huggingface.co/$hfRepo/resolve/main/$filename?download=true"
}
