package com.example.llama

import android.util.Log
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder

/**
 * Minimal, dependency-free "crawling" helpers: a plain-text weather lookup
 * (wttr.in) and a general knowledge lookup (DuckDuckGo Instant Answer API).
 * No API keys, no extra libraries -> keeps the APK small.
 *
 * Detected results are prepended as context to the user's prompt before it
 * is sent to the local model (see MainActivity.handleUserInput), so the
 * model still answers in natural language but grounded on live data.
 */
object WebInfo {
    private const val TAG = "WebInfo"
    private const val TIMEOUT_MS = 6000

    private val weatherKeywords = listOf("날씨", "weather", "기온", "온도")
    private val searchKeywords = listOf("검색", "찾아줘", "알려줘", "search", "구글", "크롤링", "crawl")
    private val stopWords = listOf(
        "날씨", "weather", "기온", "온도", "검색", "찾아줘", "알려줘", "search", "구글", "크롤링", "crawl",
        "어때", "어떄", "오늘", "현재", "지금", "좀", "알려", "줘", "해줘", "주세요", "은", "는", "이", "가",
        "의", "을", "를", "how's", "the", "is", "in", "what", "about", "tell", "me", "today", "?"
    )

    /** What the user is asking for, derived from a chat message. */
    sealed class Intent {
        data class Weather(val location: String) : Intent()
        data class Search(val query: String) : Intent()
    }

    fun detectIntent(message: String): Intent? {
        val lower = message.lowercase()
        return when {
            weatherKeywords.any { lower.contains(it) } -> Intent.Weather(extractSubject(message))
            searchKeywords.any { lower.contains(it) } -> Intent.Search(extractSubject(message))
            else -> null
        }
    }

    private fun extractSubject(message: String): String =
        message.split(Regex("\\s+"))
            .filterNot { word -> stopWords.any { word.equals(it, ignoreCase = true) } }
            .joinToString(" ")
            .trim()

    /** Plain-text weather via wttr.in; empty [location] lets it geolocate by IP. */
    suspend fun fetchWeather(location: String): String = withContext(Dispatchers.IO) {
        runCatching {
            val city = URLEncoder.encode(location, "UTF-8")
            val url = URL("https://wttr.in/$city?format=3")
            get(url, userAgent = "curl/8.0") // wttr.in serves plain text only to curl-like UAs
        }.onFailure { Log.w(TAG, "fetchWeather failed", it) }
            .getOrDefault("날씨 정보를 가져오지 못했습니다.")
    }

    /**
     * General knowledge lookup. DuckDuckGo's Instant Answer API only has data for a curated set
     * of encyclopedia/definition-style topics -- it returns completely empty for most colloquial
     * queries (e.g. "강남역 맛집"), which used to surface as a silent "couldn't find it". So this
     * falls back to a Korean Wikipedia search + summary (also no API key, much broader coverage)
     * before giving up, and the final failure message is honest about what kind of question this
     * can and can't answer (no map/business/live-price data is available without a paid API key).
     */
    suspend fun fetchSearch(query: String): String = withContext(Dispatchers.IO) {
        runCatching {
            if (query.isBlank()) return@runCatching "검색어가 비어 있습니다."
            val q = URLEncoder.encode(query, "UTF-8")
            val url = URL("https://api.duckduckgo.com/?q=$q&format=json&no_html=1&skip_disambig=1")
            val body = get(url, userAgent = "Mozilla/5.0")
            val json = JSONObject(body)
            val abstract = json.optString("AbstractText")
            if (abstract.isNotBlank()) return@runCatching abstract

            val related = json.optJSONArray("RelatedTopics")
            for (i in 0 until (related?.length() ?: 0)) {
                val text = related!!.optJSONObject(i)?.optString("Text")
                if (!text.isNullOrBlank()) return@runCatching text
            }

            fetchWikipediaSummary(query)
                ?: "검색 결과를 찾지 못했습니다: \"$query\" " +
                    "(이 기능은 백과사전형 일반 상식 질문에 적합해요. 맛집·가게·실시간 가격처럼 " +
                    "지도나 실시간 데이터가 필요한 질문은 API 키 없이는 찾기 어려워요.)"
        }.onFailure { Log.w(TAG, "fetchSearch failed", it) }
            .getOrDefault("정보를 가져오지 못했습니다.")
    }

    /** Korean Wikipedia: find the best-matching article title, then fetch its plain-text summary. */
    private fun fetchWikipediaSummary(query: String): String? = runCatching {
        val q = URLEncoder.encode(query, "UTF-8")
        val searchUrl = URL("https://ko.wikipedia.org/w/api.php?action=query&list=search&srsearch=$q&format=json&srlimit=1")
        val searchBody = get(searchUrl, userAgent = "Mozilla/5.0")
        val title = JSONObject(searchBody)
            .optJSONObject("query")
            ?.optJSONArray("search")
            ?.optJSONObject(0)
            ?.optString("title")
        if (title.isNullOrBlank()) return@runCatching null

        val titleEnc = URLEncoder.encode(title, "UTF-8")
        val summaryUrl = URL("https://ko.wikipedia.org/api/rest_v1/page/summary/$titleEnc")
        val extract = JSONObject(get(summaryUrl, userAgent = "Mozilla/5.0")).optString("extract")
        extract.ifBlank { null }
    }.onFailure { Log.w(TAG, "fetchWikipediaSummary failed", it) }.getOrNull()

    private fun get(url: URL, userAgent: String): String {
        val conn = url.openConnection() as HttpURLConnection
        conn.connectTimeout = TIMEOUT_MS
        conn.readTimeout = TIMEOUT_MS
        conn.setRequestProperty("User-Agent", userAgent)
        return try {
            conn.inputStream.bufferedReader().use { it.readText() }.trim()
        } finally {
            conn.disconnect()
        }
    }

    /** Builds the prompt actually sent to the model, grounded on fetched [info]. */
    fun buildAugmentedPrompt(userMessage: String, info: String): String =
        "다음은 실시간으로 가져온 참고 정보야:\n$info\n\n" +
            "위 참고 정보를 바탕으로 사용자 질문에 한국어로 자연스럽게 답해줘.\n" +
            "질문: $userMessage"
}
