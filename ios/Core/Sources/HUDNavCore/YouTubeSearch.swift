import Foundation

/// Official YouTube Data API search (needs the owner's own free key).
public enum HUDYouTubeSearch {
    public struct Result: Equatable {
        public let title: String, url: URL
        public init(title: String, url: URL) { self.title = title; self.url = url }
    }
    public static func request(_ query: String, key: String, bundle: String) -> URLRequest? {
        let words = query.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !words.isEmpty, !key.isEmpty, var parts = URLComponents(string: "https://www.googleapis.com/youtube/v3/search") else { return nil }
        parts.queryItems = [("part", "snippet"), ("type", "video"), ("videoEmbeddable", "true"), ("maxResults", "10"),
                            ("regionCode", "VN"), ("relevanceLanguage", "vi"), ("q", String(words.prefix(120)))].map { URLQueryItem(name: $0.0, value: $0.1) }
        guard let url = parts.url else { return nil }
        var request = URLRequest(url: url, timeoutInterval: 12)
        // In headers, so the key never ends up in a logged address.
        request.setValue(key, forHTTPHeaderField: "X-Goog-Api-Key")
        request.setValue(bundle, forHTTPHeaderField: "X-Ios-Bundle-Identifier")
        return request
    }
    public static func parse(_ data: Data) -> [Result]? {
        struct Reply: Decodable {
            struct Item: Decodable {
                struct ID: Decodable { let videoId: String? }
                struct Snippet: Decodable { let title: String }
                let id: ID, snippet: Snippet
            }
            let items: [Item]
        }
        guard let reply = try? JSONDecoder().decode(Reply.self, from: data) else { return nil }
        return reply.items.compactMap { item in
            guard let id = item.id.videoId, let url = HUDAppWire.youTubeLink("https://youtu.be/" + id) else { return nil }
            return Result(title: plain(item.snippet.title), url: url)
        }
    }
    /// Keyless YouTube web search request used when no Data API key is configured.
    public static func webSearchRequest(_ query: String) -> URLRequest? {
        let words = query.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !words.isEmpty, var parts = URLComponents(string: "https://www.youtube.com/results") else { return nil }
        parts.queryItems = [
            URLQueryItem(name: "search_query", value: String(words.prefix(120))),
            URLQueryItem(name: "hl", value: "vi"),
            URLQueryItem(name: "gl", value: "VN")
        ]
        guard let url = parts.url else { return nil }
        var request = URLRequest(url: url, timeoutInterval: 12)
        request.setValue("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36", forHTTPHeaderField: "User-Agent")
        request.setValue("vi-VN,vi;q=0.9,en;q=0.5", forHTTPHeaderField: "Accept-Language")
        return request
    }
    /// Extracts `videoRenderer` entries from YouTube's `ytInitialData` JSON blob.
    public static func parseWebSearch(_ data: Data, limit: Int = 10) -> [Result]? {
        guard limit > 0, let html = String(data: data, encoding: .utf8) else { return nil }
        let markers = ["var ytInitialData = ", "window[\"ytInitialData\"] = "]
        var jsonStart: String.Index?
        for marker in markers {
            if let range = html.range(of: marker) { jsonStart = range.upperBound; break }
        }
        guard let start = jsonStart,
              let end = html.range(of: ";</script>", range: start..<html.endIndex)?.lowerBound else { return nil }
        let slice = String(html[start..<end])
        guard let jsonData = slice.data(using: .utf8),
              let root = try? JSONSerialization.jsonObject(with: jsonData) else { return nil }

        var results: [Result] = []
        var seen: Set<String> = []
        func walk(_ node: Any) {
            if results.count >= limit { return }
            if let dict = node as? [String: Any] {
                if let vr = dict["videoRenderer"] as? [String: Any],
                   let id = vr["videoId"] as? String, id.count == 11,
                   !seen.contains(id),
                   let titleObj = vr["title"] as? [String: Any] {
                    var title = ""
                    if let runs = titleObj["runs"] as? [[String: Any]] {
                        title = runs.compactMap { $0["text"] as? String }.joined()
                    } else if let simple = titleObj["simpleText"] as? String {
                        title = simple
                    }
                    let cleanTitle = plain(title).trimmingCharacters(in: .whitespacesAndNewlines)
                    if !cleanTitle.isEmpty, let url = HUDAppWire.youTubeLink("https://www.youtube.com/watch?v=" + id) {
                        seen.insert(id)
                        results.append(Result(title: cleanTitle, url: url))
                    }
                }
                for value in dict.values { walk(value); if results.count >= limit { return } }
            } else if let arr = node as? [Any] {
                for item in arr { walk(item); if results.count >= limit { return } }
            }
        }
        walk(root)
        return results
    }
    /// Titles arrive HTML-escaped.
    static func plain(_ text: String) -> String {
        [("&quot;", "\""), ("&#39;", "'"), ("&lt;", "<"), ("&gt;", ">"), ("&amp;", "&")]
            .reduce(text) { $0.replacingOccurrences(of: $1.0, with: $1.1) }
    }
}
