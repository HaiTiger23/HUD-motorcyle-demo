import Foundation

/// Small packets behind the HUD's own apps (weather, reminders, YouTube, camera, find the phone).
/// Phone to HUD on the info characteristic; the HUD answers with 8-byte commands.
public enum HUDAppWire {
    public enum Topic: UInt8 { case find = 1, camera = 2, reminders = 3, youTube = 5, weather = 6 }
    public static let maxItems = 12, maxHours = 24

    public struct Command: Equatable {
        public let topic: Topic
        public let action: UInt8, extra: UInt8
        public let value: UInt32
        public init?(_ data: Data) {
            let b = [UInt8](data)
            guard b.count == 8, b[0] == 0x81, let topic = Topic(rawValue: b[1]) else { return nil }
            self.topic = topic; action = b[2]; extra = b[3]
            value = UInt32(b[4]) | UInt32(b[5]) << 8 | UInt32(b[6]) << 16 | UInt32(b[7]) << 24
        }
    }

    public struct Hour {
        public var temperature: Double, rain: Int, code: Int, isDay: Bool
        public init(temperature: Double, rain: Int, code: Int, isDay: Bool) {
            self.temperature = temperature; self.rain = rain; self.code = code; self.isDay = isDay
        }
    }
    /// WMO weather code to the HUD's six pictures.
    public static func sky(_ code: Int) -> UInt8 {
        switch code {
        case 0: return 0
        case 1, 2: return 1
        case 45, 48: return 3
        case 51...67, 80...82: return 4
        case 95...99: return 5
        default: return 2
        }
    }
    /// `minutes`: how long ago the first hour began.
    public static func weather(_ hours: [Hour], startHour: Int, minutes: Int, place: String, maxWrite: Int) -> Data? {
        let list = hours.prefix(min(maxHours, max(0, (maxWrite - 5) / 3)))
        guard !list.isEmpty, (0...23).contains(startHour) else { return nil }
        let age = UInt16(max(0, min(65535, minutes)))
        var data = Data([0x20, UInt8(list.count), UInt8(age & 255), UInt8(age >> 8), UInt8(startHour)])
        for hour in list {
            let degrees = hour.temperature.isFinite ? Int8(max(-60, min(60, hour.temperature.rounded()))) : 0
            data.append(contentsOf: [UInt8(bitPattern: degrees), UInt8(max(0, min(100, hour.rain))),
                                     sky(hour.code) | (hour.isDay ? 0 : 0x80)])
        }
        data.append(text(place, room: min(47, maxWrite - data.count)))
        return data
    }

    public struct Reminder {
        public var id: UInt32, title: String, due: Date?, hasTime: Bool
        public init(id: UInt32, title: String, due: Date?, hasTime: Bool) {
            self.id = id; self.title = title; self.due = due; self.hasTime = hasTime
        }
    }
    public static func reminders(_ items: [Reminder], token: UInt8, maxWrite: Int) -> [Data] {
        let list = items.prefix(maxItems)
        guard !list.isEmpty else { return [Data([0x21, token, 0, 0])] }
        return list.enumerated().map { index, item in
            var data = Data([0x21, token, UInt8(index), UInt8(list.count), item.due != nil && item.hasTime ? 1 : 0])
            let due = item.due.map { UInt32(max(1, min(Double(UInt32.max), $0.timeIntervalSince1970))) } ?? 0
            for value in [item.id, due] { data.append(contentsOf: (0..<4).map { UInt8(truncatingIfNeeded: value >> ($0 * 8)) }) }
            data.append(text(item.title.isEmpty ? "Không có tên" : item.title, room: maxWrite - data.count))
            return data
        }
    }
    public static func videos(_ titles: [String], token: UInt8, maxWrite: Int) -> [Data] {
        let list = titles.prefix(maxItems)
        guard !list.isEmpty else { return [Data([0x22, token, 0, 0])] }
        return list.enumerated().map { index, title in
            var data = Data([0x22, token, UInt8(index), UInt8(list.count)])
            data.append(text(title.isEmpty ? "Video" : title, room: maxWrite - data.count))
            return data
        }
    }
    public static func state(_ topic: Topic, _ value: UInt8, _ message: String = "", maxWrite: Int = 180) -> Data {
        Data([0x23, topic.rawValue, value]) + text(message, room: maxWrite - 3)
    }

    /// Stable 32-bit id for a reminder's long identifier (FNV-1a, never 0).
    public static func identifier(_ text: String) -> UInt32 {
        let hash = text.utf8.reduce(UInt32(2166136261)) { ($0 ^ UInt32($1)) &* 16777619 }
        return hash == 0 ? 1 : hash
    }
    private static func text(_ value: String, room: Int) -> Data {
        let line = value.replacingOccurrences(of: "\0", with: "").replacingOccurrences(of: "\n", with: " ")
        return Data(HUDVoiceWire.bounded(line, bytes: max(0, min(120, room))).utf8)
    }

    /// Video or playlist behind a pasted YouTube link; nil for anything else.
    public static func youTubeLink(_ pasted: String) -> URL? {
        let trimmed = pasted.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let parts = URLComponents(string: trimmed.contains("://") ? trimmed : "https://" + trimmed),
              parts.scheme == "https" || parts.scheme == "http", let host = parts.host?.lowercased() else { return nil }
        func valid(_ id: String?) -> String? {
            guard let id, (6...64).contains(id.count),
                  id.allSatisfy({ $0.isASCII && ($0.isLetter || $0.isNumber || $0 == "-" || $0 == "_") }) else { return nil }
            return id
        }
        func query(_ name: String) -> String? { valid(parts.queryItems?.first { $0.name == name }?.value) }
        let path = parts.path.split(separator: "/").map(String.init)
        var video: String?
        if host == "youtu.be" { video = valid(path.first) }
        else if host == "youtube.com" || host.hasSuffix(".youtube.com") {
            video = query("v")
            if video == nil, path.count > 1, ["shorts", "live", "embed"].contains(path[0]) { video = valid(path[1]) }
        } else { return nil }
        let list = query("list")
        if let video { return URL(string: "https://www.youtube.com/watch?v=\(video)" + (list.map { "&list=\($0)" } ?? "")) }
        return list.flatMap { URL(string: "https://www.youtube.com/playlist?list=\($0)") }
    }
}
