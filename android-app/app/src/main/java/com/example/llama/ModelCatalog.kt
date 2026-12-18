package com.example.llama

/**
 * Curated small language models, picked from Ollama's popular-models library and re-pointed at
 * llama.cpp-ready GGUF quants (Ollama's own format isn't plain GGUF). Q4_K_M across the board:
 * the standard best size/quality tradeoff for on-device use.
 */
object ModelCatalog {
    val models: List<ModelOption> = listOf(
        ModelOption(
            id = "tinyllama-1.1b",
            displayName = "TinyLlama 1.1B Chat",
            sizeLabel = "~0.67GB",
            description = "가장 가벼움, 저사양 기기/빠른 응답용, 품질은 가장 낮음",
            hfRepo = "TheBloke/TinyLlama-1.1B-Chat-v1.0-GGUF",
            filename = "tinyllama-1.1b-chat-v1.0.Q4_K_M.gguf"
        ),
        ModelOption(
            id = "qwen2.5-0.5b",
            displayName = "Qwen2.5 0.5B Instruct",
            sizeLabel = "~0.42GB",
            description = "초경량, 단순 응답 위주",
            hfRepo = "bartowski/Qwen2.5-0.5B-Instruct-GGUF",
            filename = "Qwen2.5-0.5B-Instruct-Q4_K_M.gguf"
        ),
        ModelOption(
            id = "llama3.2-1b",
            displayName = "Llama 3.2 1B Instruct",
            sizeLabel = "~0.77GB",
            description = "다국어 균형, Meta 공식 소형 모델",
            hfRepo = "bartowski/Llama-3.2-1B-Instruct-GGUF",
            filename = "Llama-3.2-1B-Instruct-Q4_K_M.gguf"
        ),
        ModelOption(
            id = "qwen2.5-1.5b",
            displayName = "Qwen2.5 1.5B Instruct",
            sizeLabel = "~1.04GB",
            description = "속도/품질 균형 — 기본값, 대부분 폰에 적합",
            hfRepo = "bartowski/Qwen2.5-1.5B-Instruct-GGUF",
            filename = "Qwen2.5-1.5B-Instruct-Q4_K_M.gguf"
        ),
        ModelOption(
            id = "gemma2-2b",
            displayName = "Gemma 2 2B it",
            sizeLabel = "~1.71GB",
            description = "한국어 품질 더 나음, RAM 여유 있는 기기용",
            hfRepo = "bartowski/gemma-2-2b-it-GGUF",
            filename = "gemma-2-2b-it-Q4_K_M.gguf"
        ),
        ModelOption(
            id = "qwen2.5-3b",
            displayName = "Qwen2.5 3B Instruct",
            sizeLabel = "~1.93GB",
            description = "더 똑똑함, 추론/코딩 답변이 더 안정적",
            hfRepo = "bartowski/Qwen2.5-3B-Instruct-GGUF",
            filename = "Qwen2.5-3B-Instruct-Q4_K_M.gguf"
        ),
        ModelOption(
            id = "phi3.5-mini",
            displayName = "Phi-3.5 Mini Instruct",
            sizeLabel = "~2.4GB",
            description = "Microsoft 소형 모델, 코딩/논리 추론에 강함",
            hfRepo = "bartowski/Phi-3.5-mini-instruct-GGUF",
            filename = "Phi-3.5-mini-instruct-Q4_K_M.gguf"
        ),
        ModelOption(
            id = "smolvlm-256m",
            displayName = "SmolVLM 256M Instruct (이미지 분석)",
            sizeLabel = "~0.34GB, 모델+이미지 인식기 합산",
            description = "사진을 보고 설명/질문에 답할 수 있는 초경량 비전 모델 — 글만 다루는 다른 모델보다 품질은 낮음",
            hfRepo = "ggml-org/SmolVLM-256M-Instruct-GGUF",
            filename = "SmolVLM-256M-Instruct-Q8_0.gguf",
            mmprojFilename = "mmproj-SmolVLM-256M-Instruct-f16.gguf"
        ),
    )

    const val DEFAULT_MODEL_ID = "qwen2.5-1.5b"

    fun find(id: String): ModelOption = models.find { it.id == id } ?: models.first { it.id == DEFAULT_MODEL_ID }
}
