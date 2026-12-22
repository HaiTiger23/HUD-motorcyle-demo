import Foundation

public enum VNVehicleClass: String, Codable, CaseIterable, Sendable, Identifiable {
    case motorcycle
    case moped
    case car

    public var id: String { rawValue }

    public var displayName: String {
        switch self {
        case .motorcycle: return "Xe mô tô (>50cc)"
        case .moped: return "Xe <50cc / Xe máy điện"
        case .car: return "Ô tô"
        }
    }
}

public enum VNHazardKind: UInt8, Codable, CaseIterable, Sendable, Identifiable {
    case none = 0
    case speedCamera = 1
    case redLightCamera = 2
    case railway = 3
    case tollBooth = 4
    case schoolZone = 5
    case danger = 6

    public var id: UInt8 { rawValue }

    /// Pin-able hazard kinds shown to users.
    public static var selectableCases: [VNHazardKind] {
        [.speedCamera, .redLightCamera, .railway, .tollBooth, .schoolZone, .danger]
    }

    public var displayName: String {
        switch self {
        case .none: return "Không có"
        case .speedCamera: return "Camera tốc độ"
        case .redLightCamera: return "Camera đèn đỏ"
        case .railway: return "Đường sắt"
        case .tollBooth: return "Trạm thu phí"
        case .schoolZone: return "Khu trường học"
        case .danger: return "Điểm nguy hiểm"
        }
    }

    public var shortBadge: String {
        switch self {
        case .none: return ""
        case .speedCamera: return "CAM"
        case .redLightCamera: return "ĐÈN ĐỎ"
        case .railway: return "ĐƯỜNG SẮT"
        case .tollBooth: return "THU PHÍ"
        case .schoolZone: return "TRƯỜNG"
        case .danger: return "NGUY HIỂM"
        }
    }

    public var voiceName: String {
        switch self {
        case .none: return ""
        case .speedCamera: return "camera tốc độ"
        case .redLightCamera: return "camera đèn đỏ"
        case .railway: return "đường sắt giao cắt"
        case .tollBooth: return "trạm thu phí"
        case .schoolZone: return "khu vực trường học"
        case .danger: return "đoạn đường nguy hiểm"
        }
    }
}

public enum VNLimitSource: Equatable, Sendable {
    case explicitSign
    case vietnamLaw
    case manual
    case none

    public var label: String {
        switch self {
        case .explicitSign: return "Biển / OSM"
        case .vietnamLaw: return "Luật 38/2024"
        case .manual: return "Mặc định"
        case .none: return "Không có"
        }
    }
}

public enum VNRoadClass: UInt8, Sendable {
    case other = 0
    case motorway = 1
    case trunk = 2
    case primary = 3
    case secondary = 4
    case tertiary = 5
    case residential = 6
    case livingStreet = 7
}

/// Vietnam road speed rules per Circular 38/2024/TT-BGTVT (effective 01/01/2025).
public enum VNTravelLaw {
    public static func resolveLimit(
        vehicle: VNVehicleClass,
        roadClass: VNRoadClass,
        isDualOrMultiLaneOneWay: Bool,
        inPopulatedArea: Bool,
        explicitMaxspeed: Int,
        explicitMotoMaxspeed: Int,
        lawEnabled: Bool,
        manualLimit: Int
    ) -> (limitKmh: Int, source: VNLimitSource) {
        switch vehicle {
        case .moped:
            // Legal ceiling for <50cc mopeds & electric bikes is 40 km/h unless signed lower.
            let signed = explicitMotoMaxspeed > 0 ? explicitMotoMaxspeed : explicitMaxspeed
            if signed > 0 && signed < 40 {
                return (signed, .explicitSign)
            }
            if lawEnabled {
                return (40, .vietnamLaw)
            }
            if signed > 0 {
                return (signed, .explicitSign)
            }
            return manualLimit > 0 ? (manualLimit, .manual) : (0, .none)

        case .motorcycle:
            if explicitMotoMaxspeed > 0 {
                return (explicitMotoMaxspeed, .explicitSign)
            }
            if explicitMaxspeed > 0 {
                return (explicitMaxspeed, .explicitSign)
            }
            if lawEnabled {
                if roadClass == .livingStreet {
                    return (30, .vietnamLaw)
                }
                if inPopulatedArea {
                    return (isDualOrMultiLaneOneWay ? 60 : 50, .vietnamLaw)
                } else {
                    return (isDualOrMultiLaneOneWay ? 70 : 60, .vietnamLaw)
                }
            }
            return manualLimit > 0 ? (manualLimit, .manual) : (0, .none)

        case .car:
            if explicitMaxspeed > 0 {
                return (explicitMaxspeed, .explicitSign)
            }
            if lawEnabled {
                if roadClass == .motorway {
                    return (100, .vietnamLaw)
                }
                if roadClass == .livingStreet {
                    return (30, .vietnamLaw)
                }
                if inPopulatedArea {
                    return (isDualOrMultiLaneOneWay ? 60 : 50, .vietnamLaw)
                } else {
                    return (isDualOrMultiLaneOneWay ? 90 : 80, .vietnamLaw)
                }
            }
            return manualLimit > 0 ? (manualLimit, .manual) : (0, .none)
        }
    }
}

public struct VNCustomHazard: Codable, Identifiable, Equatable, Sendable {
    public let id: UUID
    public let latitude: Double
    public let longitude: Double
    public let kind: VNHazardKind
    public let speedLimitKmh: Int?
    public let name: String
    public let createdAt: Date

    public init(
        id: UUID = UUID(),
        latitude: Double,
        longitude: Double,
        kind: VNHazardKind,
        speedLimitKmh: Int? = nil,
        name: String = "",
        createdAt: Date = Date()
    ) {
        self.id = id
        self.latitude = latitude
        self.longitude = longitude
        self.kind = kind
        self.speedLimitKmh = speedLimitKmh
        self.name = name
        self.createdAt = createdAt
    }
}

public enum VNCustomHazardParser {
    public static func parse(data: Data, fileExtension: String?) -> [VNCustomHazard] {
        let ext = (fileExtension ?? "").lowercased()
        let text = String(data: data, encoding: .utf8) ?? ""
        if ext == "gpx" || text.contains("<gpx") || text.contains("<wpt") {
            return parseGPX(text)
        }
        if ext == "json" || ext == "geojson" || text.trimmingCharacters(in: .whitespacesAndNewlines).hasPrefix("{") || text.trimmingCharacters(in: .whitespacesAndNewlines).hasPrefix("[") {
            return parseJSON(data)
        }
        return parseCSV(text)
    }

    public static func merge(existing: [VNCustomHazard], incoming: [VNCustomHazard]) -> (merged: [VNCustomHazard], added: Int) {
        var result = existing
        var added = 0
        for item in incoming {
            guard item.latitude.isFinite, item.longitude.isFinite,
                  (-90...90).contains(item.latitude), (-180...180).contains(item.longitude) else { continue }
            let duplicate = result.contains { old in
                old.kind == item.kind && distanceMetres(old.latitude, old.longitude, item.latitude, item.longitude) <= 25.0
            }
            if !duplicate {
                result.append(item)
                added += 1
            }
        }
        return (result, added)
    }

    static func distanceMetres(_ lat1: Double, _ lon1: Double, _ lat2: Double, _ lon2: Double) -> Double {
        let scale = 6_371_000.0 * Double.pi / 180.0
        let xscale = scale * cos(((lat1 + lat2) * 0.5) * Double.pi / 180.0)
        return hypot((lon2 - lon1) * xscale, (lat2 - lat1) * scale)
    }

    public static func inferKind(from text: String) -> VNHazardKind {
        let norm = text.folding(options: [.diacriticInsensitive, .caseInsensitive], locale: nil)
            .lowercased()
            .replacingOccurrences(of: "đ", with: "d")
        if norm.contains("den do") || norm.contains("redlight") || norm.contains("red_light") || norm.contains("traffic_signals") {
            return .redLightCamera
        }
        if norm.contains("duong sat") || norm.contains("tau") || norm.contains("railway") || norm.contains("level_crossing") {
            return .railway
        }
        if norm.contains("thu phi") || norm.contains("toll") {
            return .tollBooth
        }
        if norm.contains("truong") || norm.contains("school") || norm.contains("children") {
            return .schoolZone
        }
        if norm.contains("nguy hiem") || norm.contains("hazard") || norm.contains("danger") || norm.contains("cua gap") {
            return .danger
        }
        if norm.contains("camera") || norm.contains("cam") || norm.contains("phat nguoi") || norm.contains("speed") || norm.contains("toc do") {
            return .speedCamera
        }
        return .speedCamera
    }

    static func extractSpeedLimit(from text: String) -> Int? {
        let pattern = #"(?<!\d)(40|50|60|70|80|90|100|110|120)(?!\d)"#
        guard let regex = try? NSRegularExpression(pattern: pattern),
              let match = regex.firstMatch(in: text, range: NSRange(text.startIndex..., in: text)),
              let range = Range(match.range(at: 1), in: text),
              let val = Int(text[range]) else { return nil }
        return val
    }

    private static func parseKindValue(_ raw: Any?) -> VNHazardKind? {
        if let n = raw as? Int, let k = VNHazardKind(rawValue: UInt8(clamping: n)), k != .none { return k }
        if let s = raw as? String {
            if let n = Int(s.trimmingCharacters(in: .whitespaces)), let k = VNHazardKind(rawValue: UInt8(clamping: n)), k != .none {
                return k
            }
            return inferKind(from: s)
        }
        return nil
    }

    private static func parseJSON(_ data: Data) -> [VNCustomHazard] {
        guard let obj = try? JSONSerialization.jsonObject(with: data) else { return [] }
        var out: [VNCustomHazard] = []

        if let dict = obj as? [String: Any], let features = dict["features"] as? [[String: Any]] {
            for f in features {
                guard let geom = f["geometry"] as? [String: Any],
                      (geom["type"] as? String)?.lowercased() == "point",
                      let coords = geom["coordinates"] as? [Any], coords.count >= 2,
                      let lon = asDouble(coords[0]), let lat = asDouble(coords[1]) else { continue }
                let props = f["properties"] as? [String: Any] ?? [:]
                let name = (props["name"] as? String) ?? (props["title"] as? String) ?? ""
                let kindRaw = props["kind"] ?? props["type"] ?? props["hazard"]
                let kind = parseKindValue(kindRaw) ?? inferKind(from: name)
                let limit = asInt(props["speedLimit"] ?? props["speedLimitKmh"] ?? props["limit"] ?? props["maxspeed"])
                    ?? extractSpeedLimit(from: name)
                out.append(VNCustomHazard(latitude: lat, longitude: lon, kind: kind, speedLimitKmh: validLimit(limit), name: name))
            }
            return out
        }

        let items: [[String: Any]]
        if let arr = obj as? [[String: Any]] {
            items = arr
        } else if let dict = obj as? [String: Any], let nested = dict["items"] as? [[String: Any]] {
            items = nested
        } else {
            return []
        }

        for item in items {
            guard let lat = asDouble(item["lat"] ?? item["latitude"]),
                  let lon = asDouble(item["lon"] ?? item["lng"] ?? item["longitude"]) else { continue }
            let name = (item["name"] as? String) ?? (item["title"] as? String) ?? ""
            let kind = parseKindValue(item["kind"] ?? item["type"]) ?? inferKind(from: name)
            let limit = asInt(item["speedLimit"] ?? item["speedLimitKmh"] ?? item["limit"] ?? item["maxspeed"])
                ?? extractSpeedLimit(from: name)
            out.append(VNCustomHazard(latitude: lat, longitude: lon, kind: kind, speedLimitKmh: validLimit(limit), name: name))
        }
        return out
    }

    private static func parseCSV(_ text: String) -> [VNCustomHazard] {
        var out: [VNCustomHazard] = []
        let lines = text.components(separatedBy: .newlines)
        for rawLine in lines {
            let line = rawLine.trimmingCharacters(in: .whitespacesAndNewlines)
            if line.isEmpty || line.hasPrefix("#") { continue }
            let cols = line.split(separator: ",", omittingEmptySubsequences: false)
                .map { $0.trimmingCharacters(in: CharacterSet.whitespaces.union(CharacterSet(charactersIn: "\""))) }
            guard cols.count >= 2, let lat = Double(cols[0]), let lon = Double(cols[1]) else { continue }
            let typeStr = cols.count >= 3 ? cols[2] : ""
            let limitVal = cols.count >= 4 ? Int(cols[3]) : nil
            let name = cols.count >= 5 ? cols[4...].joined(separator: ", ") : typeStr
            let kind = typeStr.isEmpty ? inferKind(from: name) : (parseKindValue(typeStr) ?? inferKind(from: typeStr + " " + name))
            let limit = validLimit(limitVal ?? extractSpeedLimit(from: name))
            out.append(VNCustomHazard(latitude: lat, longitude: lon, kind: kind, speedLimitKmh: limit, name: name))
        }
        return out
    }

    private static func parseGPX(_ xml: String) -> [VNCustomHazard] {
        let wptPattern = #"<wpt\b([^>]*)>(.*?)</wpt>|<wpt\b([^>]*)/>"#
        guard let wptRegex = try? NSRegularExpression(pattern: wptPattern, options: [.dotMatchesLineSeparators, .caseInsensitive]) else { return [] }
        let latRegex = try? NSRegularExpression(pattern: #"lat\s*=\s*["']([-+]?\d+(?:\.\d+)?)["']"#, options: .caseInsensitive)
        let lonRegex = try? NSRegularExpression(pattern: #"lon\s*=\s*["']([-+]?\d+(?:\.\d+)?)["']"#, options: .caseInsensitive)

        let ns = xml as NSString
        var out: [VNCustomHazard] = []
        for m in wptRegex.matches(in: xml, range: NSRange(location: 0, length: ns.length)) {
            let attrRange = m.range(at: 1).location != NSNotFound ? m.range(at: 1) : m.range(at: 3)
            let attrs = attrRange.location != NSNotFound ? ns.substring(with: attrRange) : ""
            let body = m.range(at: 2).location != NSNotFound ? ns.substring(with: m.range(at: 2)) : ""

            guard let lat = firstCaptureDouble(latRegex, in: attrs),
                  let lon = firstCaptureDouble(lonRegex, in: attrs) else { continue }
            let name = xmlTag("name", in: body) ?? ""
            let desc = xmlTag("desc", in: body) ?? ""
            let cmt = xmlTag("cmt", in: body) ?? ""
            let type = xmlTag("type", in: body) ?? ""
            let combined = [type, name, desc, cmt].filter { !$0.isEmpty }.joined(separator: " ")
            let kind = inferKind(from: combined)
            let limit = validLimit(extractSpeedLimit(from: combined))
            out.append(VNCustomHazard(latitude: lat, longitude: lon, kind: kind, speedLimitKmh: limit, name: name.isEmpty ? type : name))
        }
        return out
    }

    private static func xmlTag(_ tag: String, in body: String) -> String? {
        let pattern = "<\(tag)\\b[^>]*>(.*?)</\(tag)>"
        guard let regex = try? NSRegularExpression(pattern: pattern, options: [.dotMatchesLineSeparators, .caseInsensitive]),
              let match = regex.firstMatch(in: body, range: NSRange(body.startIndex..., in: body)),
              let range = Range(match.range(at: 1), in: body) else { return nil }
        return body[range]
            .replacingOccurrences(of: "<![CDATA[", with: "")
            .replacingOccurrences(of: "]]>", with: "")
            .trimmingCharacters(in: .whitespacesAndNewlines)
    }

    private static func firstCaptureDouble(_ regex: NSRegularExpression?, in text: String) -> Double? {
        guard let regex,
              let match = regex.firstMatch(in: text, range: NSRange(text.startIndex..., in: text)),
              let range = Range(match.range(at: 1), in: text) else { return nil }
        return Double(text[range])
    }

    private static func asDouble(_ v: Any?) -> Double? {
        if let d = v as? Double { return d }
        if let n = v as? NSNumber { return n.doubleValue }
        if let s = v as? String { return Double(s) }
        return nil
    }

    private static func asInt(_ v: Any?) -> Int? {
        if let i = v as? Int { return i }
        if let n = v as? NSNumber { return n.intValue }
        if let s = v as? String { return Int(s) }
        return nil
    }

    private static func validLimit(_ value: Int?) -> Int? {
        guard let value, (20...140).contains(value) else { return nil }
        return value
    }
}

/// Offline spatial index backed by `vn_safety.bin` ("HUDS" v1 format).
public final class VNSafetyIndex: Sendable {
    public struct Hazard: Sendable {
        public let lat: Double
        public let lon: Double
        public let kind: VNHazardKind
        public let maxspeedKmh: Int
    }

    public struct UrbanZone: Sendable {
        public let lat: Double
        public let lon: Double
        public let radiusMetres: Double
    }

    public struct Segment: Sendable {
        public let aLat: Double
        public let aLon: Double
        public let bLat: Double
        public let bLon: Double
        public let maxspeedKmh: Int
        public let motoMaxspeedKmh: Int
        public let flags: UInt8

        public var roadClass: VNRoadClass { VNRoadClass(rawValue: flags & 0x07) ?? .other }
        public var isDualOrMultiLaneOneWay: Bool { (flags & 0x08) != 0 }
        public var urbanHint: Bool { (flags & 0x10) != 0 }
        public var ruralHint: Bool { (flags & 0x20) != 0 }
    }

    public struct Evaluation: Equatable, Sendable {
        public let limitKmh: Int
        public let limitSource: VNLimitSource
        public let hazardKind: VNHazardKind
        public let hazardMetres: Int?
        public let hazardName: String?

        public init(limitKmh: Int = 0, limitSource: VNLimitSource = .none,
                    hazardKind: VNHazardKind = .none, hazardMetres: Int? = nil, hazardName: String? = nil) {
            self.limitKmh = limitKmh
            self.limitSource = limitSource
            self.hazardKind = hazardKind
            self.hazardMetres = hazardMetres
            self.hazardName = hazardName
        }
    }

    private struct CellKey: Hashable, Sendable {
        let latBin: Int
        let lonBin: Int
    }

    private static let cellSize = 0.02

    public let hazardCount: Int
    public let urbanCount: Int
    public let wayCount: Int

    private let hazards: [Hazard]
    private let urbanZones: [UrbanZone]
    private let segments: [Segment]
    private let hazardGrid: [CellKey: [Int]]
    private let urbanGrid: [CellKey: [Int]]
    private let segmentGrid: [CellKey: [Int]]

    public init?(data: Data) {
        guard data.count >= 24 else { return nil }
        let ok = data.withUnsafeBytes { raw -> (hazards: [Hazard], urban: [UrbanZone], segments: [Segment], ways: Int)? in
            guard let base = raw.baseAddress?.assumingMemoryBound(to: UInt8.self) else { return nil }
            let count = raw.count
            guard base[0] == 0x48, base[1] == 0x55, base[2] == 0x44, base[3] == 0x53 else { return nil } // "HUDS"

            func readU8(_ off: Int) -> UInt8 { base[off] }
            func readU16(_ off: Int) -> UInt16 {
                UInt16(base[off]) | (UInt16(base[off + 1]) << 8)
            }
            func readU32(_ off: Int) -> UInt32 {
                UInt32(base[off]) | (UInt32(base[off + 1]) << 8) | (UInt32(base[off + 2]) << 16) | (UInt32(base[off + 3]) << 24)
            }
            func readI32(_ off: Int) -> Int32 {
                Int32(bitPattern: readU32(off))
            }

            let version = readU32(4)
            guard version == 1 else { return nil }
            let hCount = Int(readU32(8))
            let uCount = Int(readU32(12))
            let wCount = Int(readU32(16))

            var off = 24
            guard hCount >= 0, uCount >= 0, wCount >= 0,
                  off <= count,
                  hCount <= (count - off) / 12 else { return nil }
            var hazards: [Hazard] = []
            hazards.reserveCapacity(hCount)
            for _ in 0..<hCount {
                let lat = Double(readI32(off)) * 1e-5
                let lon = Double(readI32(off + 4)) * 1e-5
                let kind = VNHazardKind(rawValue: readU8(off + 8)) ?? .none
                let spd = Int(readU8(off + 9))
                off += 12
                if kind != .none {
                    hazards.append(Hazard(lat: lat, lon: lon, kind: kind, maxspeedKmh: spd))
                }
            }

            guard uCount <= (count - off) / 12 else { return nil }
            var urban: [UrbanZone] = []
            urban.reserveCapacity(uCount)
            for _ in 0..<uCount {
                let lat = Double(readI32(off)) * 1e-5
                let lon = Double(readI32(off + 4)) * 1e-5
                let radius = Double(readU16(off + 8))
                off += 12
                if radius > 0 {
                    urban.append(UrbanZone(lat: lat, lon: lon, radiusMetres: radius))
                }
            }

            var segments: [Segment] = []
            segments.reserveCapacity(min(wCount * 3, 250_000))
            for _ in 0..<wCount {
                guard count - off >= 6 else { return nil }
                let maxSpd = Int(readU8(off))
                let motoSpd = Int(readU8(off + 1))
                let flags = readU8(off + 2)
                let ptCount = Int(readU16(off + 4))
                off += 6
                guard ptCount <= (count - off) / 8 else { return nil }
                if ptCount >= 2 {
                    var prevLat = Double(readI32(off)) * 1e-5
                    var prevLon = Double(readI32(off + 4)) * 1e-5
                    for i in 1..<ptCount {
                        let pOff = off + i * 8
                        let lat = Double(readI32(pOff)) * 1e-5
                        let lon = Double(readI32(pOff + 4)) * 1e-5
                        segments.append(Segment(
                            aLat: prevLat, aLon: prevLon,
                            bLat: lat, bLon: lon,
                            maxspeedKmh: maxSpd,
                            motoMaxspeedKmh: motoSpd,
                            flags: flags
                        ))
                        prevLat = lat
                        prevLon = lon
                    }
                }
                off += ptCount * 8
            }
            return (hazards, urban, segments, wCount)
        }

        guard let parsed = ok else { return nil }
        self.hazards = parsed.hazards
        self.urbanZones = parsed.urban
        self.segments = parsed.segments
        self.hazardCount = parsed.hazards.count
        self.urbanCount = parsed.urban.count
        self.wayCount = parsed.ways

        var hGrid: [CellKey: [Int]] = [:]
        for (i, h) in parsed.hazards.enumerated() {
            let key = Self.cellKey(h.lat, h.lon)
            hGrid[key, default: []].append(i)
        }
        self.hazardGrid = hGrid

        var uGrid: [CellKey: [Int]] = [:]
        for (i, u) in parsed.urban.enumerated() {
            let padLat = u.radiusMetres / 111_000.0
            let padLon = padLat / max(0.2, cos(u.lat * Double.pi / 180.0))
            let minLatBin = Self.bin(u.lat - padLat), maxLatBin = Self.bin(u.lat + padLat)
            let minLonBin = Self.bin(u.lon - padLon), maxLonBin = Self.bin(u.lon + padLon)
            for la in minLatBin...maxLatBin {
                for lo in minLonBin...maxLonBin {
                    uGrid[CellKey(latBin: la, lonBin: lo), default: []].append(i)
                }
            }
        }
        self.urbanGrid = uGrid

        var sGrid: [CellKey: [Int]] = [:]
        for (i, s) in parsed.segments.enumerated() {
            let minLatBin = Self.bin(min(s.aLat, s.bLat))
            let maxLatBin = Self.bin(max(s.aLat, s.bLat))
            let minLonBin = Self.bin(min(s.aLon, s.bLon))
            let maxLonBin = Self.bin(max(s.aLon, s.bLon))
            // Guard against corrupt huge segment spanning too many bins.
            if (maxLatBin - minLatBin) <= 40 && (maxLonBin - minLonBin) <= 40 {
                for la in minLatBin...maxLatBin {
                    for lo in minLonBin...maxLonBin {
                        sGrid[CellKey(latBin: la, lonBin: lo), default: []].append(i)
                    }
                }
            }
        }
        self.segmentGrid = sGrid
    }

    /// Helper to encode a compact `HUDS` v1 binary buffer (useful for unit tests and tooling).
    public static func encode(hazards: [Hazard], urbanZones: [UrbanZone], ways: [(maxspeedKmh: Int, motoMaxspeedKmh: Int, flags: UInt8, points: [(Double, Double)])]) -> Data {
        var data = Data()
        func appendU8(_ v: UInt8) { data.append(v) }
        func appendU16(_ v: UInt16) {
            data.append(UInt8(v & 0xFF)); data.append(UInt8((v >> 8) & 0xFF))
        }
        func appendU32(_ v: UInt32) {
            for s in stride(from: 0, through: 24, by: 8) { data.append(UInt8((v >> s) & 0xFF)) }
        }
        func appendI32(_ v: Int32) { appendU32(UInt32(bitPattern: v)) }

        data.append(contentsOf: [0x48, 0x55, 0x44, 0x53]) // "HUDS"
        appendU32(1)
        appendU32(UInt32(hazards.count))
        appendU32(UInt32(urbanZones.count))
        appendU32(UInt32(ways.count))
        appendU32(0)

        for h in hazards {
            appendI32(Int32((h.lat * 1e5).rounded()))
            appendI32(Int32((h.lon * 1e5).rounded()))
            appendU8(h.kind.rawValue)
            appendU8(UInt8(clamping: h.maxspeedKmh))
            appendU16(0)
        }
        for u in urbanZones {
            appendI32(Int32((u.lat * 1e5).rounded()))
            appendI32(Int32((u.lon * 1e5).rounded()))
            appendU16(UInt16(clamping: Int(u.radiusMetres.rounded())))
            appendU16(0)
        }
        for w in ways {
            appendU8(UInt8(clamping: w.maxspeedKmh))
            appendU8(UInt8(clamping: w.motoMaxspeedKmh))
            appendU8(w.flags)
            appendU8(0)
            appendU16(UInt16(clamping: w.points.count))
            for p in w.points {
                appendI32(Int32((p.0 * 1e5).rounded()))
                appendI32(Int32((p.1 * 1e5).rounded()))
            }
        }
        return data
    }

    public func evaluate(
        latitude: Double,
        longitude: Double,
        course: Double,
        speedMps: Double,
        vehicle: VNVehicleClass,
        lawEnabled: Bool,
        manualLimit: Int,
        customHazards: [VNCustomHazard]
    ) -> Evaluation {
        let scale = 6_371_000.0 * Double.pi / 180.0
        let xscale = scale * cos(latitude * Double.pi / 180.0)
        let centerKey = Self.cellKey(latitude, longitude)

        // 1. Find nearest road segment (prefer explicit maxspeed segment if within 25 m).
        var bestSeg: Segment?
        var bestSegDist = 45.0
        var bestExplicitSeg: Segment?
        var bestExplicitDist = 45.0

        for dLat in -1...1 {
            for dLon in -1...1 {
                guard let indices = segmentGrid[CellKey(latBin: centerKey.latBin + dLat, lonBin: centerKey.lonBin + dLon)] else { continue }
                for idx in indices {
                    let s = segments[idx]
                    let ax = (s.aLon - longitude) * xscale, ay = (s.aLat - latitude) * scale
                    let bx = (s.bLon - longitude) * xscale, by = (s.bLat - latitude) * scale
                    let dx = bx - ax, dy = by - ay
                    let lenSq = dx * dx + dy * dy
                    let t = lenSq > 0 ? max(0.0, min(1.0, -(ax * dx + ay * dy) / lenSq)) : 0.0
                    let dist = hypot(ax + t * dx, ay + t * dy)
                    if dist < bestSegDist {
                        bestSegDist = dist
                        bestSeg = s
                    }
                    if (s.maxspeedKmh > 0 || s.motoMaxspeedKmh > 0) && dist < bestExplicitDist {
                        bestExplicitDist = dist
                        bestExplicitSeg = s
                    }
                }
            }
        }

        let matchedSeg: Segment?
        if let exp = bestExplicitSeg, bestExplicitDist <= bestSegDist + 25.0 {
            matchedSeg = exp
        } else {
            matchedSeg = bestSeg
        }

        // 2. Check urban zone membership.
        var insideUrbanZone = false
        if let zones = urbanGrid[centerKey] {
            for idx in zones {
                let u = urbanZones[idx]
                let dist = hypot((u.lon - longitude) * xscale, (u.lat - latitude) * scale)
                if dist <= u.radiusMetres {
                    insideUrbanZone = true
                    break
                }
            }
        }

        // 3. Check custom hazard speed-limit override within 60 m.
        var customLimit: Int?
        var customLimitDist = 60.0
        for ch in customHazards {
            guard let spd = ch.speedLimitKmh, spd > 0 else { continue }
            let dist = hypot((ch.longitude - longitude) * xscale, (ch.latitude - latitude) * scale)
            if dist <= customLimitDist {
                customLimitDist = dist
                customLimit = spd
            }
        }

        let resolvedLimit: (limitKmh: Int, source: VNLimitSource)
        if let customLimit {
            resolvedLimit = (customLimit, .explicitSign)
        } else if let seg = matchedSeg {
            let inPopulated: Bool
            if seg.ruralHint {
                inPopulated = false
            } else if seg.urbanHint || seg.roadClass == .residential || seg.roadClass == .livingStreet {
                inPopulated = true
            } else {
                inPopulated = insideUrbanZone
            }
            resolvedLimit = VNTravelLaw.resolveLimit(
                vehicle: vehicle,
                roadClass: seg.roadClass,
                isDualOrMultiLaneOneWay: seg.isDualOrMultiLaneOneWay,
                inPopulatedArea: inPopulated,
                explicitMaxspeed: seg.maxspeedKmh,
                explicitMotoMaxspeed: seg.motoMaxspeedKmh,
                lawEnabled: lawEnabled,
                manualLimit: manualLimit
            )
        } else if lawEnabled {
            resolvedLimit = VNTravelLaw.resolveLimit(
                vehicle: vehicle,
                roadClass: .other,
                isDualOrMultiLaneOneWay: false,
                inPopulatedArea: insideUrbanZone,
                explicitMaxspeed: 0,
                explicitMotoMaxspeed: 0,
                lawEnabled: true,
                manualLimit: manualLimit
            )
        } else {
            resolvedLimit = manualLimit > 0 ? (manualLimit, .manual) : (0, .none)
        }

        // 4. Nearest upcoming hazard within 400 m (heading cone <= 55° when moving, <= 250 m when stationary).
        let hasCourse = course >= 0 && speedMps >= 1.5
        var bestDist = 401.0
        var bestKind: VNHazardKind = .none
        var bestName: String?

        func consider(lat: Double, lon: Double, kind: VNHazardKind, name: String?) {
            guard kind != .none else { return }
            let cx = (lon - longitude) * xscale
            let cy = (lat - latitude) * scale
            let dist = hypot(cx, cy)
            guard dist < bestDist else { return }
            if hasCourse {
                let bearing = (atan2(cx, cy) * 180.0 / .pi + 360.0).truncatingRemainder(dividingBy: 360.0)
                guard HUDMapCadence.headingChange(course, bearing) <= 55.0 else { return }
            } else if dist > 250.0 {
                return
            }
            bestDist = dist
            bestKind = kind
            bestName = name
        }

        for dLat in -1...1 {
            for dLon in -1...1 {
                guard let indices = hazardGrid[CellKey(latBin: centerKey.latBin + dLat, lonBin: centerKey.lonBin + dLon)] else { continue }
                for idx in indices {
                    let h = hazards[idx]
                    consider(lat: h.lat, lon: h.lon, kind: h.kind, name: nil)
                }
            }
        }
        for ch in customHazards {
            consider(lat: ch.latitude, lon: ch.longitude, kind: ch.kind, name: ch.name.isEmpty ? nil : ch.name)
        }

        return Evaluation(
            limitKmh: resolvedLimit.limitKmh,
            limitSource: resolvedLimit.source,
            hazardKind: bestKind,
            hazardMetres: bestDist <= 400.0 ? Int(bestDist.rounded()) : nil,
            hazardName: bestName
        )
    }

    public struct MapHazardAnnotation: Identifiable, Equatable, Sendable {
        public let id: String
        public let lat: Double
        public let lon: Double
        public let kind: VNHazardKind
        public let maxspeedKmh: Int
        public let name: String
        public let isCustom: Bool

        public init(id: String, lat: Double, lon: Double, kind: VNHazardKind, maxspeedKmh: Int, name: String, isCustom: Bool) {
            self.id = id
            self.lat = lat
            self.lon = lon
            self.kind = kind
            self.maxspeedKmh = maxspeedKmh
            self.name = name
            self.isCustom = isCustom
        }
    }

    public struct MapSpeedBadge: Identifiable, Equatable, Sendable {
        public let id: String
        public let lat: Double
        public let lon: Double
        public let limitKmh: Int

        public init(id: String, lat: Double, lon: Double, limitKmh: Int) {
            self.id = id
            self.lat = lat
            self.lon = lon
            self.limitKmh = limitKmh
        }
    }

    public func visibleAnnotations(
        minLat: Double,
        maxLat: Double,
        minLon: Double,
        maxLon: Double,
        vehicle: VNVehicleClass,
        customHazards: [VNCustomHazard],
        maxHazards: Int = 60,
        maxSpeedBadges: Int = 40
    ) -> (hazards: [MapHazardAnnotation], speedBadges: [MapSpeedBadge]) {
        let latSpan = max(0.0, maxLat - minLat)
        let lonSpan = max(0.0, maxLon - minLon)
        var outHazards: [MapHazardAnnotation] = []
        var outBadges: [MapSpeedBadge] = []

        // 1. Always include custom hazards inside the viewport first.
        for ch in customHazards where ch.kind != .none {
            guard ch.latitude >= minLat && ch.latitude <= maxLat &&
                  ch.longitude >= minLon && ch.longitude <= maxLon else { continue }
            outHazards.append(MapHazardAnnotation(
                id: "c_\(ch.id.uuidString)",
                lat: ch.latitude,
                lon: ch.longitude,
                kind: ch.kind,
                maxspeedKmh: ch.speedLimitKmh ?? 0,
                name: ch.name.isEmpty ? ch.kind.displayName : ch.name,
                isCustom: true
            ))
        }

        // 2. Offline OSM hazards when zoomed in reasonably.
        if latSpan <= 0.35 && lonSpan <= 0.35 {
            let minLatBin = Self.bin(minLat), maxLatBin = Self.bin(maxLat)
            let minLonBin = Self.bin(minLon), maxLonBin = Self.bin(maxLon)
            var candidates: [(priority: Int, hazard: Hazard, idx: Int)] = []
            for la in minLatBin...maxLatBin {
                for lo in minLonBin...maxLonBin {
                    guard let indices = hazardGrid[CellKey(latBin: la, lonBin: lo)] else { continue }
                    for idx in indices {
                        let h = hazards[idx]
                        guard h.lat >= minLat && h.lat <= maxLat &&
                              h.lon >= minLon && h.lon <= maxLon else { continue }
                        let priority: Int
                        switch h.kind {
                        case .speedCamera, .redLightCamera: priority = 0
                        case .schoolZone, .danger: priority = 1
                        case .tollBooth: priority = 2
                        case .railway: priority = 3
                        case .none: continue
                        }
                        candidates.append((priority, h, idx))
                    }
                }
            }
            candidates.sort { $0.priority != $1.priority ? $0.priority < $1.priority : $0.idx < $1.idx }

            let viewportSpanMetres = max(latSpan, lonSpan) * 111_000.0
            let minSpacingMetres = max(60.0, viewportSpanMetres / 14.0)
            let thinCellDeg = minSpacingMetres / 111_000.0
            var seenByKind: [UInt8: Set<CellKey>] = [:]

            for item in candidates {
                if outHazards.count >= maxHazards { break }
                let h = item.hazard
                let bucket = CellKey(latBin: Int(floor(h.lat / thinCellDeg)), lonBin: Int(floor(h.lon / thinCellDeg)))
                if seenByKind[h.kind.rawValue]?.contains(bucket) == true { continue }
                seenByKind[h.kind.rawValue, default: []].insert(bucket)
                outHazards.append(MapHazardAnnotation(
                    id: "o_\(item.idx)",
                    lat: h.lat,
                    lon: h.lon,
                    kind: h.kind,
                    maxspeedKmh: h.maxspeedKmh,
                    name: h.kind.displayName,
                    isCustom: false
                ))
            }
        }

        // 3. Explicit road speed-limit badges when zoomed in closely.
        if latSpan <= 0.15 && lonSpan <= 0.15 {
            let minLatBin = Self.bin(minLat), maxLatBin = Self.bin(maxLat)
            let minLonBin = Self.bin(minLon), maxLonBin = Self.bin(maxLon)
            let bucketSize = max(0.0022, latSpan / 6.5)
            var seenBuckets: Set<CellKey> = []
            var seenSegIds: Set<Int> = []

            outer: for la in minLatBin...maxLatBin {
                for lo in minLonBin...maxLonBin {
                    guard let indices = segmentGrid[CellKey(latBin: la, lonBin: lo)] else { continue }
                    for idx in indices {
                        if !seenSegIds.insert(idx).inserted { continue }
                        let s = segments[idx]
                        let rawLimit: Int
                        if vehicle == .motorcycle {
                            rawLimit = s.motoMaxspeedKmh > 0 ? s.motoMaxspeedKmh : s.maxspeedKmh
                        } else if vehicle == .moped {
                            rawLimit = s.maxspeedKmh > 0 ? min(40, s.maxspeedKmh) : 0
                        } else {
                            rawLimit = s.maxspeedKmh
                        }
                        guard rawLimit > 0 else { continue }
                        let midLat = 0.5 * (s.aLat + s.bLat)
                        let midLon = 0.5 * (s.aLon + s.bLon)
                        guard midLat >= minLat && midLat <= maxLat &&
                              midLon >= minLon && midLon <= maxLon else { continue }
                        let bucket = CellKey(
                            latBin: Int(floor(midLat / bucketSize)),
                            lonBin: Int(floor(midLon / bucketSize))
                        )
                        if !seenBuckets.insert(bucket).inserted { continue }
                        outBadges.append(MapSpeedBadge(
                            id: "s_\(bucket.latBin)_\(bucket.lonBin)",
                            lat: midLat,
                            lon: midLon,
                            limitKmh: rawLimit
                        ))
                        if outBadges.count >= maxSpeedBadges { break outer }
                    }
                }
            }
        }

        return (outHazards, outBadges)
    }

    private static func bin(_ coord: Double) -> Int {
        Int(floor(coord / cellSize))
    }

    private static func cellKey(_ lat: Double, _ lon: Double) -> CellKey {
        CellKey(latBin: bin(lat), lonBin: bin(lon))
    }
}
