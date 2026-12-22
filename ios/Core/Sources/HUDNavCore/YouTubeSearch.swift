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
    /// Titles arrive HTML-escaped.
    static func plain(_ text: String) -> String {
        [("&quot;", "\""), ("&#39;", "'"), ("&lt;", "<"), ("&gt;", ">"), ("&amp;", "&")]
            .reduce(text) { $0.replacingOccurrences(of: $1.0, with: $1.1) }
    }
}
