import Foundation

/// Minimal, dependency-free "crawling" helpers: a plain-text weather lookup
/// (wttr.in) and a general knowledge lookup (DuckDuckGo Instant Answer API).
/// No API keys, no extra libraries.
///
/// Detected results are prepended as context to the user's prompt before it
/// is sent to the local model, so the model still answers in natural
/// language but grounded on live data.
enum WebInfo {
    enum Intent {
        case weather(location: String)
        case search(query: String)
    }

    private static let weatherKeywords = ["날씨", "weather", "기온", "온도"]
    private static let searchKeywords = ["검색", "찾아줘", "알려줘", "search", "구글", "크롤링", "crawl"]
    private static let stopWords: Set<String> = [
        "날씨", "weather", "기온", "온도", "검색", "찾아줘", "알려줘", "search", "구글", "크롤링", "crawl",
        "어때", "어떄", "오늘", "현재", "지금", "좀", "알려", "줘", "해줘", "주세요", "은", "는", "이", "가",
        "의", "을", "를", "how's", "the", "is", "in", "what", "about", "tell", "me", "today", "?"
    ]

    static func detectIntent(_ message: String) -> Intent? {
        let lower = message.lowercased()
        if weatherKeywords.contains(where: { lower.contains($0) }) {
            return .weather(location: extractSubject(message))
        }
        if searchKeywords.contains(where: { lower.contains($0) }) {
            return .search(query: extractSubject(message))
        }
        return nil
    }

    private static func extractSubject(_ message: String) -> String {
        message
            .split(separator: " ")
            .filter { word in !stopWords.contains(word.lowercased()) }
            .joined(separator: " ")
            .trimmingCharacters(in: .whitespaces)
    }

    /// Plain-text weather via wttr.in; empty `location` lets it geolocate by IP.
    static func fetchWeather(_ location: String) async -> String {
        guard let encoded = location.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed),
              let url = URL(string: "https://wttr.in/\(encoded)?format=3") else {
            return "날씨 정보를 가져오지 못했습니다."
        }
        var request = URLRequest(url: url)
        request.setValue("curl/8.0", forHTTPHeaderField: "User-Agent") // wttr.in serves plain text only to curl-like UAs
        request.timeoutInterval = 6

        do {
            let (data, _) = try await URLSession.shared.data(for: request)
            let text = String(data: data, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines)
            return text?.isEmpty == false ? text! : "날씨 정보를 가져오지 못했습니다."
        } catch {
            return "날씨 정보를 가져오지 못했습니다."
        }
    }

    /// DuckDuckGo Instant Answer API: no key, JSON, works best for factual/wiki queries.
    static func fetchSearch(_ query: String) async -> String {
        guard !query.trimmingCharacters(in: .whitespaces).isEmpty else {
            return "검색어가 비어 있습니다."
        }
        guard let encoded = query.addingPercentEncoding(withAllowedCharacters: .urlQueryAllowed),
              let url = URL(string: "https://api.duckduckgo.com/?q=\(encoded)&format=json&no_html=1&skip_disambig=1") else {
            return "정보를 가져오지 못했습니다."
        }
        var request = URLRequest(url: url)
        request.setValue("Mozilla/5.0", forHTTPHeaderField: "User-Agent")
        request.timeoutInterval = 6

        do {
            let (data, _) = try await URLSession.shared.data(for: request)
            guard let json = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
                return "정보를 가져오지 못했습니다."
            }
            if let abstract = json["AbstractText"] as? String, !abstract.isEmpty {
                return abstract
            }
            if let related = json["RelatedTopics"] as? [[String: Any]] {
                for topic in related {
                    if let text = topic["Text"] as? String, !text.isEmpty {
                        return text
                    }
                }
            }
            return "검색 결과를 찾지 못했습니다: \"\(query)\""
        } catch {
            return "정보를 가져오지 못했습니다."
        }
    }

    /// Builds the prompt actually sent to the model, grounded on fetched `info`.
    static func buildAugmentedPrompt(userMessage: String, info: String) -> String {
        """
        다음은 실시간으로 가져온 참고 정보야:
        \(info)

        위 참고 정보를 바탕으로 사용자 질문에 한국어로 자연스럽게 답해줘.
        질문: \(userMessage)
        """
    }
}
