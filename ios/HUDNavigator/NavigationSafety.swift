import Foundation
import MapKit
import CoreLocation
import AVFoundation

struct RoadSpeedSegment: Sendable {
    let aLat: Double, aLon: Double
    let bLat: Double, bLon: Double
    let maxspeedKmh: Int
}

struct SpeedCameraPoint: Sendable {
    let latitude: Double
    let longitude: Double
    let maxspeedKmh: Int?
}

/// Offline-first Vietnam safety engine backed by bundled `vn_safety.bin` + Circular 38/2024/TT-BGTVT rules.
/// Falls back to Overpass API only when `vn_safety.bin` is missing or the route is outside Vietnam.
actor VietnamRoadSafety {
    private var vnIndex: VNSafetyIndex?
    private var vnLoadAttempted = false

    // Fallback Overpass storage (used only outside Vietnam or when vn_safety.bin is unavailable).
    private var fallbackSegments: [RoadSpeedSegment] = []
    private var fallbackCameras: [SpeedCameraPoint] = []
    private var fallbackLoaded = false

    private static let session: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 8
        config.timeoutIntervalForResource = 10
        config.httpAdditionalHeaders = ["User-Agent": "HUDConnect/0.1 (https://github.com/HaiTiger23/HUD-motorcyle-demo)"]
        return URLSession(configuration: config)
    }()

    func ensureOfflineIndexLoaded() -> (wayCount: Int, hazardCount: Int, urbanCount: Int)? {
        if !vnLoadAttempted {
            vnLoadAttempted = true
            if let url = Bundle.main.url(forResource: "vn_safety", withExtension: "bin"),
               let data = try? Data(contentsOf: url, options: .mappedIfSafe),
               let index = VNSafetyIndex(data: data) {
                vnIndex = index
            }
        }
        guard let vnIndex else { return nil }
        return (vnIndex.wayCount, vnIndex.hazardCount, vnIndex.urbanCount)
    }

    func clearRouteFallback() {
        fallbackSegments = []
        fallbackCameras = []
        fallbackLoaded = false
    }

    private static func insideVietnam(lat: Double, lon: Double) -> Bool {
        (8.0...23.6).contains(lat) && (102.0...110.0).contains(lon)
    }

    func loadRoute(for coordinates: [CLLocationCoordinate2D]) async {
        guard coordinates.count >= 2 else { return }
        if ensureOfflineIndexLoaded() != nil {
            let anyOutside = coordinates.contains { !Self.insideVietnam(lat: $0.latitude, lon: $0.longitude) }
            if !anyOutside {
                clearRouteFallback()
                return
            }
        }
        // Fallback: query Overpass when offline dataset is missing or route leaves Vietnam.
        var minLat = 90.0, maxLat = -90.0, minLon = 180.0, maxLon = -180.0
        for c in coordinates {
            minLat = min(minLat, c.latitude); maxLat = max(maxLat, c.latitude)
            minLon = min(minLon, c.longitude); maxLon = max(maxLon, c.longitude)
        }
        let pad = 0.002
        minLat -= pad; maxLat += pad; minLon -= pad; maxLon += pad
        guard (maxLat - minLat) <= 0.6, (maxLon - minLon) <= 0.6 else { return }

        let query = String(
            format: "[out:json][timeout:8];(way[\"highway\"][\"maxspeed\"](%.5f,%.5f,%.5f,%.5f);node[\"highway\"=\"speed_camera\"](%.5f,%.5f,%.5f,%.5f););out body geom;",
            minLat, minLon, maxLat, maxLon, minLat, minLon, maxLat, maxLon
        )
        var request = URLRequest(url: URL(string: "https://overpass-api.de/api/interpreter")!)
        request.httpMethod = "POST"
        request.setValue("application/x-www-form-urlencoded", forHTTPHeaderField: "Content-Type")
        request.httpBody = Data(("data=" + (query.addingPercentEncoding(withAllowedCharacters: .urlQueryAllowed) ?? "")).utf8)

        do {
            let (data, response) = try await Self.session.data(for: request)
            guard !Task.isCancelled, (response as? HTTPURLResponse)?.statusCode == 200 else { return }
            guard let root = try JSONSerialization.jsonObject(with: data) as? [String: Any],
                  let elements = root["elements"] as? [[String: Any]] else { return }

            var parsedSegments: [RoadSpeedSegment] = []
            var parsedCameras: [SpeedCameraPoint] = []
            for element in elements {
                let type = element["type"] as? String ?? ""
                let tags = element["tags"] as? [String: Any]
                if type == "node", tags?["highway"] as? String == "speed_camera",
                   let lat = element["lat"] as? Double, let lon = element["lon"] as? Double {
                    let limit = (tags?["maxspeed"] as? String).flatMap(Self.parseMaxspeed)
                    parsedCameras.append(SpeedCameraPoint(latitude: lat, longitude: lon, maxspeedKmh: limit))
                } else if type == "way",
                          let rawSpeed = tags?["maxspeed"] as? String,
                          let limit = Self.parseMaxspeed(rawSpeed),
                          let geom = element["geometry"] as? [[String: Any]], geom.count >= 2 {
                    for i in 0..<(geom.count - 1) {
                        guard let lat1 = geom[i]["lat"] as? Double, let lon1 = geom[i]["lon"] as? Double,
                              let lat2 = geom[i + 1]["lat"] as? Double, let lon2 = geom[i + 1]["lon"] as? Double else { continue }
                        parsedSegments.append(RoadSpeedSegment(aLat: lat1, aLon: lon1, bLat: lat2, bLon: lon2, maxspeedKmh: limit))
                    }
                }
            }
            fallbackSegments = parsedSegments
            fallbackCameras = parsedCameras
            fallbackLoaded = true
            let segCount = fallbackSegments.count, camCount = fallbackCameras.count
            await MainActor.run {
                HUDDiagnostics.record("HUD Overpass fallback: ways=\(segCount); cameras=\(camCount)")
            }
        } catch {
            // Silent fallback to law/manual limit when offline / rate-limited.
        }
    }

    func evaluate(
        at location: CLLocation,
        vehicle: VNVehicleClass,
        offlineDataEnabled: Bool,
        lawEnabled: Bool,
        manualLimit: Int,
        customHazards: [VNCustomHazard]
    ) -> VNSafetyIndex.Evaluation {
        let lat = location.coordinate.latitude
        let lon = location.coordinate.longitude

        if offlineDataEnabled, Self.insideVietnam(lat: lat, lon: lon) {
            _ = ensureOfflineIndexLoaded()
            if let vnIndex {
                return vnIndex.evaluate(
                    latitude: lat,
                    longitude: lon,
                    course: location.course,
                    speedMps: location.speed,
                    vehicle: vehicle,
                    lawEnabled: lawEnabled,
                    manualLimit: manualLimit,
                    customHazards: customHazards
                )
            }
        }

        // Fallback evaluation using Overpass (if loaded) + custom hazards + manual/law limit.
        let scale = 6_371_000.0 * Double.pi / 180.0
        let xscale = scale * cos(lat * Double.pi / 180.0)

        var bestLimit = 0
        var bestSource: VNLimitSource = .none
        if offlineDataEnabled && fallbackLoaded {
            var bestDist = 45.0
            for s in fallbackSegments {
                let ax = (s.aLon - lon) * xscale, ay = (s.aLat - lat) * scale
                let bx = (s.bLon - lon) * xscale, by = (s.bLat - lat) * scale
                let dx = bx - ax, dy = by - ay
                let lenSq = dx * dx + dy * dy
                let t = lenSq > 0 ? max(0.0, min(1.0, -(ax * dx + ay * dy) / lenSq)) : 0.0
                let dist = hypot(ax + t * dx, ay + t * dy)
                if dist < bestDist {
                    bestDist = dist
                    bestLimit = s.maxspeedKmh
                    bestSource = .explicitSign
                }
            }
        }
        // Check custom hazard speed-limit override within 60 m.
        var customDist = 60.0
        for ch in customHazards {
            guard let spd = ch.speedLimitKmh, spd > 0 else { continue }
            let dist = hypot((ch.longitude - lon) * xscale, (ch.latitude - lat) * scale)
            if dist <= customDist {
                customDist = dist
                bestLimit = spd
                bestSource = .explicitSign
            }
        }
        if bestLimit == 0 {
            if lawEnabled {
                let resolved = VNTravelLaw.resolveLimit(
                    vehicle: vehicle, roadClass: .other, isDualOrMultiLaneOneWay: false,
                    inPopulatedArea: true, explicitMaxspeed: 0, explicitMotoMaxspeed: 0,
                    lawEnabled: true, manualLimit: manualLimit
                )
                bestLimit = resolved.limitKmh
                bestSource = resolved.source
            } else if manualLimit > 0 {
                bestLimit = manualLimit
                bestSource = .manual
            }
        }

        let hasCourse = location.course >= 0 && location.speed >= 1.5
        var bestCam = 401.0
        var bestKind: VNHazardKind = .none
        var bestName: String?

        func consider(_ hLat: Double, _ hLon: Double, _ kind: VNHazardKind, _ name: String?) {
            let cx = (hLon - lon) * xscale
            let cy = (hLat - lat) * scale
            let dist = hypot(cx, cy)
            guard dist < bestCam else { return }
            if hasCourse {
                let bearing = (atan2(cx, cy) * 180.0 / .pi + 360.0).truncatingRemainder(dividingBy: 360.0)
                guard HUDMapCadence.headingChange(location.course, bearing) <= 55.0 else { return }
            } else if dist > 250.0 {
                return
            }
            bestCam = dist
            bestKind = kind
            bestName = name
        }

        if offlineDataEnabled && fallbackLoaded {
            for cam in fallbackCameras {
                consider(cam.latitude, cam.longitude, .speedCamera, nil)
            }
        }
        for ch in customHazards {
            consider(ch.latitude, ch.longitude, ch.kind, ch.name.isEmpty ? nil : ch.name)
        }

        return VNSafetyIndex.Evaluation(
            limitKmh: bestLimit,
            limitSource: bestSource,
            hazardKind: bestKind,
            hazardMetres: bestCam <= 400.0 ? Int(bestCam.rounded()) : nil,
            hazardName: bestName
        )
    }

    func visibleAnnotations(
        in region: MKCoordinateRegion,
        vehicle: VNVehicleClass,
        offlineDataEnabled: Bool,
        customHazards: [VNCustomHazard]
    ) -> (hazards: [VNSafetyIndex.MapHazardAnnotation], speedBadges: [VNSafetyIndex.MapSpeedBadge]) {
        let minLat = region.center.latitude - region.span.latitudeDelta * 0.55
        let maxLat = region.center.latitude + region.span.latitudeDelta * 0.55
        let minLon = region.center.longitude - region.span.longitudeDelta * 0.55
        let maxLon = region.center.longitude + region.span.longitudeDelta * 0.55

        if offlineDataEnabled {
            _ = ensureOfflineIndexLoaded()
            if let vnIndex {
                return vnIndex.visibleAnnotations(
                    minLat: minLat, maxLat: maxLat,
                    minLon: minLon, maxLon: maxLon,
                    vehicle: vehicle,
                    customHazards: customHazards
                )
            }
        }

        let customOnly = customHazards.compactMap { ch -> VNSafetyIndex.MapHazardAnnotation? in
            guard ch.kind != .none,
                  ch.latitude >= minLat && ch.latitude <= maxLat,
                  ch.longitude >= minLon && ch.longitude <= maxLon else { return nil }
            return VNSafetyIndex.MapHazardAnnotation(
                id: "c_\(ch.id.uuidString)",
                lat: ch.latitude,
                lon: ch.longitude,
                kind: ch.kind,
                maxspeedKmh: ch.speedLimitKmh ?? 0,
                name: ch.name.isEmpty ? ch.kind.displayName : ch.name,
                isCustom: true
            )
        }
        return (customOnly, [])
    }

    private nonisolated static func parseMaxspeed(_ raw: String) -> Int? {
        let digits = raw.prefix { $0.isNumber || $0 == " " }.trimmingCharacters(in: .whitespaces)
        guard let value = Int(digits), (10...140).contains(value) else { return nil }
        if raw.lowercased().contains("mph") {
            return Int((Double(value) * 1.60934).rounded())
        }
        return value
    }
}

/// Offline Vietnamese turn-by-turn voice prompts over iPhone speaker or Bluetooth helmet headset.
@MainActor final class TurnVoiceSpeaker {
    private let synthesizer = AVSpeechSynthesizer()

    func speak(_ text: String) {
        let clean = text.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !clean.isEmpty else { return }
        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .voicePrompt, options: [.duckOthers, .mixWithOthers])
        try? session.setActive(true)
        if synthesizer.isSpeaking { synthesizer.stopSpeaking(at: .immediate) }
        let utterance = AVSpeechUtterance(string: clean)
        utterance.voice = AVSpeechSynthesisVoice(language: "vi-VN")
        utterance.rate = AVSpeechUtteranceDefaultSpeechRate * 1.04
        synthesizer.speak(utterance)
    }

    func stop() {
        if synthesizer.isSpeaking { synthesizer.stopSpeaking(at: .immediate) }
    }
}

extension NavigationModel {
    func saveSafetySettings() {
        UserDefaults.standard.set(vehicleClass.rawValue, forKey: "hudVehicleClass")
        UserDefaults.standard.set(vietnamLawEnabled, forKey: "hudVietnamLawEnabled")
        UserDefaults.standard.set(manualSpeedLimitKmh, forKey: "hudManualSpeedLimit")
        UserDefaults.standard.set(osmSafetyEnabled, forKey: "hudOSMSafetyEnabled")
        UserDefaults.standard.set(turnBeepEnabled, forKey: "hudTurnBeepEnabled")
        UserDefaults.standard.set(voiceGuidanceEnabled, forKey: "hudVoiceGuidanceEnabled")
        lastSafetyKey = ""
        refreshIdleSafety(for: simulating ? simulationFix : (latest ?? locations.location))
        refreshMapAnnotations(for: lastMapRegion)
    }

    func saveCustomHazards() {
        if let data = try? JSONEncoder().encode(customHazards) {
            UserDefaults.standard.set(data, forKey: "hudCustomHazards")
        }
        lastSafetyKey = ""
        refreshIdleSafety(for: simulating ? simulationFix : (latest ?? locations.location))
        refreshMapAnnotations(for: lastMapRegion)
    }

    func preloadOfflineSafety() {
        Task { [weak self] in
            guard let self else { return }
            if let stats = await self.roadSafety.ensureOfflineIndexLoaded() {
                let fmt = NumberFormatter()
                fmt.numberStyle = .decimal
                fmt.groupingSeparator = "."
                let ways = fmt.string(from: NSNumber(value: stats.wayCount)) ?? "\(stats.wayCount)"
                let hazards = fmt.string(from: NSNumber(value: stats.hazardCount)) ?? "\(stats.hazardCount)"
                let urban = fmt.string(from: NSNumber(value: stats.urbanCount)) ?? "\(stats.urbanCount)"
                self.offlineSafetySummary = "\(ways) đoạn đường · \(hazards) biển/camera · \(urban) khu dân cư"
            } else {
                self.offlineSafetySummary = "Chưa có dữ liệu offline (dùng Luật 38/2024 & Overpass)"
            }
            let anchor = self.simulating ? self.simulationFix : (self.latest ?? self.locations.location)
            self.refreshIdleSafety(for: anchor)
            if let region = self.lastMapRegion {
                self.refreshMapAnnotations(for: region)
            } else if let coord = anchor?.coordinate {
                self.refreshMapAnnotations(for: MKCoordinateRegion(
                    center: coord,
                    span: MKCoordinateSpan(latitudeDelta: 0.025, longitudeDelta: 0.025)
                ))
            }
        }
    }

    func refreshIdleSafety(for fix: CLLocation?) {
        guard let fix else { return }
        let now = Date()
        if activeSpeedLimitKmh > 0 && !lastSafetyKey.isEmpty && now.timeIntervalSince(lastIdleSafetyEvalAt) < 1.5 {
            return
        }
        lastIdleSafetyEvalAt = now
        updateSafetyAndTurnCues(for: fix, step: nil, toTurn: nil)
    }

    func refreshMapAnnotations(for region: MKCoordinateRegion?) {
        guard let region else { return }
        lastMapRegion = region
        let vehicle = vehicleClass
        let offlineEnabled = osmSafetyEnabled
        let custom = customHazards
        Task { @MainActor [weak self] in
            guard let self else { return }
            let result = await self.roadSafety.visibleAnnotations(
                in: region,
                vehicle: vehicle,
                offlineDataEnabled: offlineEnabled,
                customHazards: custom
            )
            self.visibleMapHazards = result.hazards
            self.visibleSpeedBadges = result.speedBadges
        }
    }

    @discardableResult
    func addCustomHazard(kind: VNHazardKind, speedLimitKmh: Int?, name: String) -> Bool {
        guard let loc = simulating ? simulationFix : (latest ?? locations.location) else {
            hazardImportStatus = "Chưa có vị trí GPS hiện tại để ghim."
            return false
        }
        let cleanName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        let entry = VNCustomHazard(
            latitude: loc.coordinate.latitude,
            longitude: loc.coordinate.longitude,
            kind: kind,
            speedLimitKmh: (speedLimitKmh ?? 0) > 0 ? speedLimitKmh : nil,
            name: cleanName.isEmpty ? kind.displayName : cleanName
        )
        customHazards.insert(entry, at: 0)
        saveCustomHazards()
        hazardImportStatus = "Đã ghim: \(entry.name)"
        return true
    }

    func importCustomHazards(from url: URL) {
        let accessed = url.startAccessingSecurityScopedResource()
        defer { if accessed { url.stopAccessingSecurityScopedResource() } }
        guard let data = try? Data(contentsOf: url) else {
            hazardImportStatus = "Không đọc được file."
            return
        }
        let parsed = VNCustomHazardParser.parse(data: data, fileExtension: url.pathExtension)
        guard !parsed.isEmpty else {
            hazardImportStatus = "Không tìm thấy tọa độ hợp lệ (hỗ trợ GPX, JSON/GeoJSON, CSV)."
            return
        }
        let merged = VNCustomHazardParser.merge(existing: customHazards, incoming: parsed)
        customHazards = merged.merged
        saveCustomHazards()
        hazardImportStatus = "Đã nhập \(merged.added)/\(parsed.count) điểm mới (bỏ qua điểm trùng)."
    }

    func removeCustomHazards(at offsets: IndexSet) {
        customHazards.remove(atOffsets: offsets)
        saveCustomHazards()
    }

    func clearCustomHazards() {
        customHazards.removeAll()
        saveCustomHazards()
        hazardImportStatus = "Đã xóa toàn bộ điểm đã lưu."
    }

    func startRouteSupportServices(for route: MKRoute) {
        stopRouteSupportServices(sendClear: false)
        let coordinates = (0..<route.polyline.pointCount).map { route.polyline.points()[$0].coordinate }
        if osmSafetyEnabled {
            safetyLoadTask = Task { [weak self] in
                guard let self else { return }
                await self.roadSafety.loadRoute(for: coordinates)
            }
        }
        prefetchTask = Task {
            _ = await HUDBackgroundMap.shared.prefetchCorridor(coordinates: coordinates)
        }
    }

    func stopRouteSupportServices(sendClear: Bool = true) {
        safetyLoadTask?.cancel(); safetyLoadTask = nil
        prefetchTask?.cancel(); prefetchTask = nil
        turnSpeaker.stop()
        turnCueTracker.reset()
        activeSpeedLimitKmh = 0
        activeLimitSource = .none
        upcomingCameraMetres = nil
        upcomingHazardKind = .none
        overspeeding = false
        lastSafetyKey = ""
        lastHazardVoiceKey = ""
        lastSafetySentAt = .distantPast
        Task { await roadSafety.clearRouteFallback() }
        if sendClear && bluetooth.ready {
            _ = bluetooth.sendInfo(HUDWire.safety(
                limitKmh: 0, cameraMetres: nil, overspeed: false,
                cameraWarning: false, limitIsOSM: false, alertTone: 0, alertSeq: 0,
                limitIsEstimated: false, hazardKind: 0
            ))
        }
    }

    func updateSafetyAndTurnCues(for fix: CLLocation, step: HUDRouteStep?, toTurn: Double?) {
        let speedKmh: Double
        if simulating {
            speedKmh = max(0, fix.speed * 3.6)
        } else if let valid = latestSpeed {
            speedKmh = valid
        } else {
            speedKmh = 0
        }

        let vehicle = vehicleClass
        let offlineEnabled = osmSafetyEnabled
        let lawEnabled = vietnamLawEnabled
        let manualLimit = manualSpeedLimitKmh
        let custom = customHazards

        Task { @MainActor [weak self] in
            guard let self else { return }
            let evaluation = await self.roadSafety.evaluate(
                at: fix,
                vehicle: vehicle,
                offlineDataEnabled: offlineEnabled,
                lawEnabled: lawEnabled,
                manualLimit: manualLimit,
                customHazards: custom
            )
            let effectiveLimit = evaluation.limitKmh
            let camDist = evaluation.hazardMetres
            let hazardKind = evaluation.hazardKind
            let isOverspeed = effectiveLimit > 0 && speedKmh > Double(effectiveLimit) + 2.0
            let isHazardWarn = hazardKind != .none && (camDist ?? Int.max) <= 400

            self.activeSpeedLimitKmh = effectiveLimit
            self.activeLimitSource = evaluation.limitSource
            self.upcomingCameraMetres = camDist
            self.upcomingHazardKind = hazardKind
            self.overspeeding = isOverspeed

            guard self.bluetooth.ready || self.navigating || speedKmh >= 5.0 else { return }

            var tone: UInt8 = 0
            if self.navigating, let step, let toTurn,
               let cue = self.turnCueTracker.update(stepEnd: step.end, distanceToTurn: toTurn, maneuver: step.maneuver) {
                switch cue {
                case .approach200m:
                    if self.turnBeepEnabled { tone = 1 }
                    if self.voiceGuidanceEnabled { self.turnSpeaker.speak("200 mét nữa, \(step.text)") }
                case .imminent50m:
                    if self.turnBeepEnabled { tone = 2 }
                    if self.voiceGuidanceEnabled { self.turnSpeaker.speak("Chuẩn bị \(step.text)") }
                case .arrived:
                    if self.turnBeepEnabled { tone = 2 }
                    if self.voiceGuidanceEnabled { self.turnSpeaker.speak("Bạn đã đến nơi") }
                }
            }
            if isHazardWarn, let camDist, self.voiceGuidanceEnabled, (self.navigating || speedKmh >= 5.0) {
                let voiceKey = "\(hazardKind.rawValue)|\(evaluation.hazardName ?? "")"
                if voiceKey != self.lastHazardVoiceKey || Date().timeIntervalSince(self.lastHazardVoiceAt) >= 20.0 {
                    let rounded = max(50, (camDist / 50) * 50)
                    self.turnSpeaker.speak("Phía trước \(rounded) mét có \(hazardKind.voiceName)")
                    self.lastHazardVoiceKey = voiceKey
                    self.lastHazardVoiceAt = Date()
                }
            }
            guard self.bluetooth.ready else { return }
            if tone == 0 && (isOverspeed || isHazardWarn) && Date().timeIntervalSince(self.lastWarningBeepAt) >= 15.0 {
                tone = 3
                self.lastWarningBeepAt = Date()
            }

            let isOSM = evaluation.limitSource == .explicitSign
            let isEst = evaluation.limitSource == .vietnamLaw
            let key = "\(effectiveLimit)|\(isOSM)|\(isEst)|\(hazardKind.rawValue)|\(camDist ?? -1)|\(isOverspeed)|\(isHazardWarn)"
            if tone != 0 || key != self.lastSafetyKey || Date().timeIntervalSince(self.lastSafetySentAt) >= 5.0 {
                if tone != 0 {
                    self.safetyAlertSeq = self.safetyAlertSeq == 255 ? 1 : self.safetyAlertSeq &+ 1
                }
                let packet = HUDWire.safety(
                    limitKmh: effectiveLimit,
                    cameraMetres: camDist,
                    overspeed: isOverspeed,
                    cameraWarning: isHazardWarn,
                    limitIsOSM: isOSM,
                    alertTone: tone,
                    alertSeq: self.safetyAlertSeq,
                    limitIsEstimated: isEst,
                    hazardKind: hazardKind.rawValue
                )
                if self.bluetooth.sendInfo(packet) {
                    self.lastSafetyKey = key
                    self.lastSafetySentAt = Date()
                }
            }
        }
    }
}
