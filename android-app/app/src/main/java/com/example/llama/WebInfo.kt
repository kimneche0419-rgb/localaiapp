package com.example.llama

import android.text.Html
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
    private val newsKeywords = listOf("뉴스", "news", "기사", "속보")
    // Checked before searchKeywords below: "주가"/"시세" would otherwise also match the generic
    // "알려줘" search trigger and fall through to the Wikipedia-backed general search, which has
    // no live price data at all.
    private val stockKeywords = listOf("주가", "주식", "stock", "증시", "시세")
    private val searchKeywords = listOf("검색", "찾아줘", "알려줘", "search", "구글", "크롤링", "crawl")
    private val stopWords = listOf(
        "날씨", "weather", "기온", "온도", "뉴스", "news", "기사", "속보",
        "주가", "주식", "stock", "증시", "시세",
        "검색", "찾아줘", "알려줘", "search", "구글", "크롤링", "crawl",
        "관련", "어때", "어떄", "오늘", "오늘자", "현재", "지금", "좀", "알려", "줘", "해줘", "주세요",
        "은", "는", "이", "가", "의", "을", "를",
        "how's", "the", "is", "in", "what", "about", "tell", "me", "today", "?"
    )

    /** What the user is asking for, derived from a chat message. */
    sealed class Intent {
        data class Weather(val location: String) : Intent()
        data class News(val topic: String) : Intent()
        data class Search(val query: String) : Intent()
        data class Stock(val symbol: String) : Intent()
    }

    fun detectIntent(message: String): Intent? {
        val lower = message.lowercase()
        return when {
            weatherKeywords.any { lower.contains(it) } -> Intent.Weather(extractSubject(message))
            newsKeywords.any { lower.contains(it) } -> Intent.News(extractSubject(message))
            stockKeywords.any { lower.contains(it) } -> Intent.Stock(extractSubject(message))
            searchKeywords.any { lower.contains(it) } -> Intent.Search(extractSubject(message))
            else -> null
        }
    }

    private val trailingParticles = listOf("를", "을", "은", "는", "이", "가", "의")
    private val intentKeywords = (weatherKeywords + newsKeywords + stockKeywords + searchKeywords)
        .sortedByDescending { it.length } // longer matches first, e.g. "날씨" before any 1-char overlap

    private fun extractSubject(message: String): String =
        message.split(Regex("\\s+"))
            .map { word -> stripIntentKeywordSubstrings(word) }
            .map { word -> stripTrailingParticle(word) }
            .filterNot { word -> word.isBlank() || stopWords.any { word.equals(it, ignoreCase = true) } }
            .joinToString(" ")
            .trim()

    /**
     * Removes any embedded intent-trigger keyword from within a token, not just whole-word
     * matches. Korean compound words attach without a space ("ai뉴스를" is one token, not
     * "ai" + "뉴스" + "를"), so a plain whole-word stopword filter never catches the "뉴스" part
     * and it leaks into the search topic verbatim, producing a useless literal-string query.
     */
    private fun stripIntentKeywordSubstrings(word: String): String {
        var result = word
        for (keyword in intentKeywords) {
            result = result.replace(keyword, "", ignoreCase = true)
        }
        return result
    }

    /**
     * Strips one trailing Korean object/topic particle syllable ("코드를" -> "코드", "ai를" -> "ai").
     * Applied unconditionally after intent-keyword removal above, since a search topic that's one
     * syllable short is still a fine query (search engines tolerate it fine), while leaving a bare
     * leftover particle like "를" in the topic is not.
     */
    private fun stripTrailingParticle(word: String): String {
        for (particle in trailingParticles) {
            if (word.length > particle.length && word.endsWith(particle)) return word.removeSuffix(particle)
        }
        return word
    }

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
     * Current news headlines via Google News RSS (no API key, no screen-scraping of search
     * result pages). News queries used to fall through to [fetchSearch] -> Wikipedia, which is an
     * encyclopedia and kept returning the same generic "연합뉴스" (Yonhap News Agency) definition
     * article for any "뉴스" query regardless of topic. This fetches real, query-relevant,
     * same-day headlines instead; a blank [topic] returns Google's current top headlines for KR.
     */
    suspend fun fetchNews(topic: String): String = withContext(Dispatchers.IO) {
        runCatching {
            val url = if (topic.isBlank()) {
                URL("https://news.google.com/rss?hl=ko&gl=KR&ceid=KR:ko")
            } else {
                val q = URLEncoder.encode(topic, "UTF-8")
                URL("https://news.google.com/rss/search?q=$q&hl=ko&gl=KR&ceid=KR:ko")
            }
            val body = get(url, userAgent = "Mozilla/5.0")
            val titles = Regex("<title>(.*?)</title>")
                .findAll(body)
                .map { Html.fromHtml(it.groupValues[1], Html.FROM_HTML_MODE_LEGACY).toString() }
                .drop(2) // first two <title> entries are the feed's own title, not articles
                .take(5)
                .toList()
            if (titles.isEmpty()) {
                "\"$topic\" 관련 뉴스를 찾지 못했습니다."
            } else {
                titles.mapIndexed { i, t -> "${i + 1}. $t" }.joinToString("\n")
            }
        }.onFailure { Log.w(TAG, "fetchNews failed", it) }
            .getOrDefault("뉴스를 가져오지 못했습니다.")
    }

    // A handful of the most commonly asked-about Korean tickers, so "삼성전자 주가" works without
    // the user ever typing a ticker code. Anything not in this map falls through to Yahoo Finance
    // in [fetchStock] below, which covers every US ticker (and still works for an unmapped Korean
    // company if the user types its 6-digit KRX code directly, e.g. "005930.KS").
    private val koreanTickers = mapOf(
        "삼성전자" to "005930", "sk하이닉스" to "000660", "네이버" to "035420", "naver" to "035420",
        "카카오" to "035720", "현대차" to "005380", "기아" to "000270", "lg에너지솔루션" to "373220",
        "삼성바이오로직스" to "207940", "셀트리온" to "068270", "posco홀딩스" to "005490",
        "삼성sdi" to "006400", "lg화학" to "051910", "kb금융" to "105560", "신한지주" to "055550",
        "현대모비스" to "012330", "한화에어로스페이스" to "012450"
    )

    /** Live stock price via Naver Finance (for mapped Korean tickers) or Yahoo Finance (for
     * anything else, including raw ticker symbols like "AAPL" or "005930.KS"). No API key. */
    suspend fun fetchStock(symbol: String): String = withContext(Dispatchers.IO) {
        if (symbol.isBlank()) return@withContext "종목명을 알려주세요."
        val krCode = koreanTickers[symbol.lowercase().replace(" ", "")]
        runCatching {
            if (krCode != null) fetchKoreanStock(krCode) else fetchYahooStock(symbol)
        }.onFailure { Log.w(TAG, "fetchStock failed for '$symbol'", it) }
            .getOrDefault("\"$symbol\" 주가 정보를 가져오지 못했습니다.")
    }

    private fun fetchKoreanStock(code: String): String {
        val url = URL("https://polling.finance.naver.com/api/realtime/domestic/stock/$code")
        val data = JSONObject(get(url, userAgent = "Mozilla/5.0"))
            .getJSONArray("datas").getJSONObject(0)
        val name = data.getString("stockName")
        val price = data.getString("closePrice")
        val diff = data.getString("compareToPreviousClosePrice")
        val direction = data.getJSONObject("compareToPreviousPrice").getString("text")
        val ratio = data.getString("fluctuationsRatio")
        return "$name: ${price}원 ($direction $diff, ${ratio}%)"
    }

    private fun fetchYahooStock(symbol: String): String {
        val encoded = URLEncoder.encode(symbol, "UTF-8")
        val url = URL("https://query1.finance.yahoo.com/v8/finance/chart/$encoded")
        val meta = JSONObject(get(url, userAgent = "Mozilla/5.0"))
            .getJSONObject("chart").getJSONArray("result").getJSONObject(0).getJSONObject("meta")
        val name = meta.optString("longName", meta.optString("symbol", symbol))
        val price = meta.getDouble("regularMarketPrice")
        val changePercent = meta.optDouble("regularMarketChangePercent", 0.0)
        val currency = meta.optString("currency", "")
        val direction = if (changePercent >= 0) "상승" else "하락"
        return "$name: $price $currency ($direction ${"%.2f".format(Math.abs(changePercent))}%)"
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
