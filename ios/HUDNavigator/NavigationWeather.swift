import Foundation
import CoreLocation

extension NavigationModel {
    // MARK: Today's distance

    static func dayKey(_ date: Date = Date()) -> Int {
        let c = Calendar.current.dateComponents([.year, .month, .day], from: date)
        return (c.year ?? 0) * 10000 + (c.month ?? 0) * 100 + (c.day ?? 0)
    }

    /// Adds movement between good fixes; ignores GPS jitter while standing still and gaps/jumps.
    func addTodayDistance(_ fix: CLLocation) {
        let key = Self.dayKey(fix.timestamp)
        if key != todayKey { todayKey = key; todayMetres = 0; distanceFix = nil; saveToday() }
        guard fix.horizontalAccuracy <= 25 else { return }
        guard let last = distanceFix else { distanceFix = fix; return }
        let gap = fix.timestamp.timeIntervalSince(last.timestamp)
        let step = fix.distance(from: last)
        guard gap > 0, gap < 120, step < 2000 else { distanceFix = fix; return }  // gap or jump: restart
        let moving = fix.speed >= 0 ? fix.speed >= 1.4 : step > 15   // ~5 km/h
        guard moving, step >= 3 else { return }  // standing still: keep the anchor, ignore jitter
        distanceFix = fix
        todayMetres += step
        if Int(todayMetres) / 100 != Int(todayMetres - step) / 100 { saveToday() }
    }

    func saveToday() {
        UserDefaults.standard.set(todayMetres, forKey: "hudTodayMetres")
        UserDefaults.standard.set(todayKey, forKey: "hudTodayKey")
    }

    func sendToday() {
        let key = Self.dayKey()
        let metres = todayKey == key ? todayMetres : 0
        guard abs(metres - todaySent) >= 50 || Date().timeIntervalSince(todaySentAt) > 60 else { return }
        var data = Data([4])
        for v in [UInt32(max(0, min(Double(UInt32.max), metres.rounded()))), UInt32(key)] {
            data.append(contentsOf: [UInt8(v & 255), UInt8(v >> 8 & 255), UInt8(v >> 16 & 255), UInt8(v >> 24)])
        }
        if bluetooth.sendInfo(data) { todaySent = metres; todaySentAt = Date() }
    }

    // MARK: Ride info and weather for the HUD

    /// Turn, distance left and ETA, sent every 2 s (or on change) while guiding on an Apple Maps route.
    func sendRideInfo() {
        if Date().timeIntervalSince(weatherSentAt) > 60, let wire = weatherWire(), bluetooth.sendInfo(wire) { weatherSentAt = Date() }
        // No fresh GPS fix (indoors, parked): still fetch the forecast for the last known place.
        if bluetooth.ready, weatherPayload == nil || Date().timeIntervalSince(weatherFetchedAt) > 20 * 60,
           let anchor = weatherAnchor() { refreshWeatherIfNeeded(anchor) }
        sendToday()
        if bluetooth.ready, !navigating, let fix = latest {
            updateSafetyAndTurnCues(for: fix, step: nil, toTurn: nil)
        }
        guard navigating, !externalGuidance, let route, let geometry else { return }
        let total = geometry.cumulative.last ?? route.distance
        let left = max(0, total - progress)
        let upcoming = HUDRouteStep.upcoming(in: steps, progress: progress)
        let next = upcoming.first
        let toTurn = max(0, (next?.end ?? total) - progress)
        let seconds = simulating ? left / (Self.simulationSpeed * Double(simulationRate))
            : route.distance > 0 ? route.expectedTravelTime * left / route.distance : 0
        let eta = Date().addingTimeInterval(seconds)
        let parts = Calendar.current.dateComponents([.hour, .minute], from: eta)
        let etaMinute = UInt16((parts.hour ?? 0) * 60 + (parts.minute ?? 0))
        let text = next?.text ?? "Đến điểm đến"
        let maneuver = next?.maneuver ?? UInt8(Maneuver.arrive)
        let following = upcoming.following
        if let activeFix = simulating ? simulationFix : latest {
            updateSafetyAndTurnCues(for: activeFix, step: next, toTurn: toTurn)
        }
        let key = "\(Int(toTurn / 10))|\(Int(left / 50))|\(etaMinute)|\(maneuver)|\(text)|\(following?.maneuver ?? 255)|\(following?.metresAfter ?? 0)|\(simulating)"
        guard key != tripSentKey || Date().timeIntervalSince(tripSentAt) > 2 else { return }
        func metres(_ value: Double) -> UInt32 { UInt32(max(0, min(Double(UInt32.max), value.rounded()))) }
        guard let data = HUDWire.trip(remaining: metres(left), toTurn: metres(toTurn), etaMinute: etaMinute,
            maneuver: maneuver, instruction: text, following: following, simulating: simulating,
            maxWrite: bluetooth.infoPayloadLimit) else { return }
        if bluetooth.sendInfo(data) { tripSentAt = Date(); tripSentKey = key }
    }

    /// Text-only classification (no geometry), kept for callers without a route.
    nonisolated static func maneuver(_ instruction: String) -> Int { Maneuver.classify(instruction, turn: nil, last: false) }

    func refreshWeatherIfNeeded(_ fix: CLLocation) {
        guard !weatherLoading, Date() >= weatherRetryAt else { return }
        let moved = weatherLocation.map { fix.distance(from: $0) > 5000 } ?? true
        guard moved || Date().timeIntervalSince(weatherFetchedAt) > 20 * 60 else { return }
        weatherLoading = true
        Task { await loadWeather(fix) }
    }

    /// Best place to ask the forecast for: the current fix, else a recent system fix, else
    /// the place of the last forecast (weather is good to ~5 km, so an old fix is fine).
    func weatherAnchor() -> CLLocation? {
        if let latest { return latest }
        if let known = locations.location, known.horizontalAccuracy >= 0, known.horizontalAccuracy <= 5000,
           abs(known.timestamp.timeIntervalSinceNow) < 6 * 3600 { return known }
        return weatherLocation
    }

    /// Packet with the forecast's age (minutes) in bytes 10-11 so the HUD can tell a stale copy
    /// from a fresh one; this app re-sends the cached packet every minute.
    func weatherWire() -> Data? {
        guard var data = weatherPayload, data.count == 12 else { return nil }
        let minutes = UInt16(max(0, min(65535, Date().timeIntervalSince(weatherFetchedAt) / 60)))
        data[10] = UInt8(minutes & 255); data[11] = UInt8(minutes >> 8)
        return data
    }

    func loadWeatherCache() {
        guard let stored = UserDefaults.standard.data(forKey: Self.weatherCacheKey),
              let cache = try? JSONDecoder().decode(WeatherCache.self, from: stored),
              cache.payload.count == 12, Date().timeIntervalSince(cache.fetchedAt) < 12 * 3600 else { return }
        weatherPayload = cache.payload; weatherFetchedAt = cache.fetchedAt
        weatherLocation = CLLocation(latitude: cache.latitude, longitude: cache.longitude)
        sunriseMinute = cache.sunrise; sunsetMinute = cache.sunset
        if Date().timeIntervalSince(cache.fetchedAt) < 3 * 3600 { rainForecast = cache.rainForecast; rainLikely = cache.rainLikely }
    }

    func saveWeatherCache(_ fix: CLLocation) {
        guard let payload = weatherPayload else { return }
        let cache = WeatherCache(payload: payload, fetchedAt: weatherFetchedAt, latitude: fix.coordinate.latitude,
            longitude: fix.coordinate.longitude, rainForecast: rainForecast, rainLikely: rainLikely,
            sunrise: sunriseMinute, sunset: sunsetMinute)
        if let data = try? JSONEncoder().encode(cache) { UserDefaults.standard.set(data, forKey: Self.weatherCacheKey) }
    }

    /// Fallback when the full forecast cannot be fetched or parsed: just the current temperature.
    /// Rain chance 255 tells the HUD there is no rain outlook, so it shows the temperature only.
    func loadTemperatureOnly(_ fix: CLLocation) async {
        let c = fix.coordinate
        guard let url = URL(string: String(format: "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m&timezone=auto", c.latitude, c.longitude)) else { return }
        struct Reply: Decodable { struct Current: Decodable { let temperature_2m: Double }; let current: Current }
        guard let (data, response) = try? await URLSession.shared.data(from: url),
              (response as? HTTPURLResponse)?.statusCode == 200,
              let reply = try? JSONDecoder().decode(Reply.self, from: data) else {
            HUDDiagnostics.record("HUD weather: temperature fallback failed"); return
        }
        let temp = Int16(max(-999, min(999, (reply.current.temperature_2m * 10).rounded())))
        // Keep the previous sunrise/sunset if a full forecast ever provided them.
        let rise: UInt16 = weatherPayload.map { UInt16($0[6]) | UInt16($0[7]) << 8 } ?? 0xFFFF
        let set: UInt16 = weatherPayload.map { UInt16($0[8]) | UInt16($0[9]) << 8 } ?? 0xFFFF
        var payload = Data([3, 255])
        for v in [UInt16(0xFFFF), UInt16(bitPattern: temp), rise, set, 0] { payload.append(contentsOf: [UInt8(v & 255), UInt8(v >> 8)]) }
        weatherPayload = payload; weatherFetchedAt = Date(); weatherLocation = fix; weatherSentAt = .distantPast
        rainLikely = false
        rainForecast = "\(Int(reply.current.temperature_2m.rounded()))° · chưa có dự báo mưa"
        saveWeatherCache(fix)
        HUDDiagnostics.record("HUD weather: temperature only")
        if let wire = weatherWire(), bluetooth.sendInfo(wire) { weatherSentAt = Date() }
    }

    /// Open-Meteo (free, no key): rain chance for the next 3 hours plus sunrise/sunset for HUD auto-brightness.
    func loadWeather(_ fix: CLLocation) async {
        defer { weatherLoading = false }
        let c = fix.coordinate
        let url = URL(string: String(format: "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,precipitation&hourly=precipitation_probability,precipitation&daily=sunrise,sunset&timezone=auto&forecast_days=2", c.latitude, c.longitude))!
        struct Reply: Decodable {
            struct Current: Decodable { let temperature_2m: Double; let precipitation: Double? }
            struct Hourly: Decodable { let time: [String]; let precipitation_probability: [Int?]; let precipitation: [Double?] }
            struct Daily: Decodable { let sunrise: [String]; let sunset: [String] }
            let utc_offset_seconds: Int; let current: Current; let hourly: Hourly; let daily: Daily
        }
        guard let (data, response) = try? await URLSession.shared.data(from: url),
              (response as? HTTPURLResponse)?.statusCode == 200,
              let reply = try? JSONDecoder().decode(Reply.self, from: data) else {
            HUDDiagnostics.record("HUD weather: fetch failed")
            weatherRetryAt = Date().addingTimeInterval(45)   // do not retry on every GPS fix
            await loadTemperatureOnly(fix)
            return
        }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX"); formatter.dateFormat = "yyyy-MM-dd'T'HH:mm"
        formatter.timeZone = TimeZone(secondsFromGMT: reply.utc_offset_seconds)
        let now = Date()
        var chance = 0, rainIn: Int? = nil
        for (i, stamp) in reply.hourly.time.enumerated() {
            guard let start = formatter.date(from: stamp) else { continue }
            let end = start.addingTimeInterval(3600)
            if end <= now || start > now.addingTimeInterval(3 * 3600) { continue }
            let p = i < reply.hourly.precipitation_probability.count ? reply.hourly.precipitation_probability[i] ?? 0 : 0
            let mm = i < reply.hourly.precipitation.count ? reply.hourly.precipitation[i] ?? 0 : 0
            chance = max(chance, p)
            if rainIn == nil && (p >= 40 || mm >= 0.3) { rainIn = max(0, Int(start.timeIntervalSince(now) / 60)) }
        }
        if (reply.current.precipitation ?? 0) >= 0.1 { rainIn = 0; chance = max(chance, 60) }
        func minuteOfDay(_ s: String) -> UInt16 {
            let hm = s.suffix(5).split(separator: ":").compactMap { Int($0) }
            return hm.count == 2 ? UInt16(hm[0] * 60 + hm[1]) : 0xFFFF
        }
        let rise = reply.daily.sunrise.first.map(minuteOfDay) ?? 0xFFFF
        let set = reply.daily.sunset.first.map(minuteOfDay) ?? 0xFFFF
        if rise < 1440 && set < 1440 && rise < set { sunriseMinute = Int(rise); sunsetMinute = Int(set) }
        let temp = Int16(max(-999, min(999, (reply.current.temperature_2m * 10).rounded())))
        let wait = UInt16(rainIn.map { min($0, 0xFFFE) } ?? 0xFFFF)
        var payload = Data([3, UInt8(min(100, chance))])
        for v in [wait, UInt16(bitPattern: temp), rise, set, 0] { payload.append(contentsOf: [UInt8(v & 255), UInt8(v >> 8)]) }
        weatherPayload = payload; weatherFetchedAt = now; weatherLocation = fix; weatherSentAt = .distantPast
        rainLikely = rainIn != nil && chance >= 40
        let degrees = Int((reply.current.temperature_2m).rounded())
        if !rainLikely { rainForecast = "\(degrees)° · Không mưa trong 3 giờ tới" }
        else if let rainIn, rainIn < 30 { rainForecast = "Đang/sắp mưa (\(chance)%)" }
        else if let rainIn {
            let hour = Calendar.current.component(.hour, from: now.addingTimeInterval(Double(rainIn) * 60))
            rainForecast = "Mưa \(chance)% lúc \(hour)h"
        }
        HUDDiagnostics.record("HUD weather: chance=\(chance) rainIn=\(rainIn ?? -1) sunrise=\(rise) sunset=\(set)")
        saveWeatherCache(fix)
        if let wire = weatherWire(), bluetooth.sendInfo(wire) { weatherSentAt = Date() }
    }

}
