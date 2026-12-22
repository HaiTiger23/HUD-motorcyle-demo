import Foundation
import MapKit
import CoreLocation

extension NavigationModel {
    func find(_ query: String) {
        guard query.trimmingCharacters(in: .whitespacesAndNewlines).count >= 2 else { return }
        search?.cancel(); results = []
        let request = MKLocalSearch.Request()
        request.naturalLanguageQuery = query
        if let latest {
            request.region = MKCoordinateRegion(center: latest.coordinate, latitudinalMeters: 20000, longitudinalMeters: 20000)
        }
        let operation = MKLocalSearch(request: request)
        search = operation; searching = true; status = "Đang tìm địa điểm…"
        operation.start { [weak self, weak operation] response, error in
            Task { @MainActor in
                guard let self, self.search === operation else { return }
                let items = response?.mapItems ?? []
                if items.isEmpty, request.region.span.latitudeDelta > 0 && request.region.span.latitudeDelta < 1 {
                    // Nothing nearby: search the whole country before giving up.
                    let wide = MKLocalSearch.Request(); wide.naturalLanguageQuery = query
                    wide.region = MKCoordinateRegion(center: request.region.center, latitudinalMeters: 1_500_000, longitudinalMeters: 1_500_000)
                    let retry = MKLocalSearch(request: wide); self.search = retry
                    retry.start { [weak self, weak retry] response, error in
                        Task { @MainActor in
                            guard let self, self.search === retry else { return }
                            self.searching = false
                            self.results = response?.mapItems ?? []
                            self.status = self.results.isEmpty ? "Không tìm thấy địa điểm" : "Chọn điểm đến"
                        }
                    }
                    return
                }
                self.searching = false
                self.results = items
                self.status = error?.localizedDescription ?? (self.results.isEmpty ? "Không tìm thấy địa điểm" : "Chọn điểm đến")
            }
        }
    }
    func clearSearch() {
        search?.cancel(); search = nil; searching = false; results = []
        status = "Nhập địa điểm hoặc địa chỉ"
    }
    /// Places for a spoken/typed name, the way the app's search box finds them:
    /// 1. MKLocalSearchCompleter suggestions (what Apple Maps autocompletes), each resolved
    ///    to a map item; 2. plain-language search within 20 km; 3. the same nationwide.
    func placeSearch(_ query: String) async -> (items: [MKMapItem], source: String) {
        let near = latest?.coordinate
        let suggestions = await OneShotCompleter().results(for: query, near: near)
        var items: [MKMapItem] = []
        for completion in suggestions.prefix(6) where !completion.title.isEmpty {
            if Task.isCancelled { break }
            if let item = try? await MKLocalSearch(request: MKLocalSearch.Request(completion: completion)).start().mapItems.first {
                let duplicate = items.contains { existing in
                    existing.name == item.name &&
                    (existing.placemark.location?.distance(from: item.placemark.location ?? CLLocation()) ?? 1e9) < 50
                }
                if !duplicate { items.append(item) }
            }
        }
        if !items.isEmpty { return (items, "suggestions") }
        for metres in [20_000.0, 1_500_000.0] {
            let request = MKLocalSearch.Request(); request.naturalLanguageQuery = query
            if let near { request.region = MKCoordinateRegion(center: near, latitudinalMeters: metres, longitudinalMeters: metres) }
            if let found = try? await MKLocalSearch(request: request).start().mapItems, !found.isEmpty {
                return (found, metres < 100_000 ? "nearby" : "nationwide")
            }
        }
        return ([], "none")
    }

    func importShared(_ text: String) async {
        guard !importing else { return }
        importing = true; importStatus = "Đang đọc điểm đến được chia sẻ…"
        defer { importing = false }
        guard var url = MapShare.firstURL(in: text), MapShare.allowed(url) else {
            importStatus = "Chưa nhận ra đường dẫn địa điểm. Hãy chia sẻ từ Google Maps hoặc Apple Maps."; return
        }
        if MapShare.place(from: url) == nil {
            do {
                let config = URLSessionConfiguration.ephemeral; config.timeoutIntervalForRequest = 15
                let session = URLSession(configuration: config, delegate: MapLinkRedirectGuard(), delegateQueue: nil)
                defer { session.invalidateAndCancel() }
                // Only resolve redirects; do not download the full Maps web page.
                let (_, response) = try await session.bytes(from: url)
                if let resolved = response.url, MapShare.allowed(resolved) { url = resolved }
            } catch { importStatus = "Chưa mở được đường dẫn. Kiểm tra mạng rồi chia sẻ lại."; return }
        }
        guard let place = MapShare.place(from: url) else {
            importStatus = "Đường dẫn này chưa chứa vị trí đọc được. Bạn có thể tìm tên địa điểm hoặc chọn trên bản đồ."; return
        }
        if navigating { stop() }
        if let lat = place.latitude, let lon = place.longitude {
            let item = MKMapItem(placemark: MKPlacemark(coordinate: CLLocationCoordinate2D(latitude: lat, longitude: lon)))
            item.name = place.query
            prepare(to: item); importVersion += 1
            importStatus = "Đã nhận điểm đến. Xem tuyến trước khi bắt đầu."
        } else {
            importQuery = place.query; find(place.query)
            importStatus = "Chọn địa điểm đúng trong kết quả tìm kiếm."
        }
    }
    func startGoogleGuidance() {
        stop(); destination = nil
        externalGuidance = true; navigating = true; destinationName = "Theo Google Maps"
        instruction = "Chỉ dẫn từ thông báo Google Maps"
        status = "Nền bản đồ theo GPS · mở Google Maps để chỉ đường"
        locations.allowsBackgroundLocationUpdates = true
        locations.showsBackgroundLocationIndicator = true
        requestLocation(); lastRender = .distantPast; renderIfNeeded()
    }
    func prepare(to item: MKMapItem) {
        endHUDPreparationLocation()
        endHUDBackground()
        hudSelectionFromAI=false
        hudChoiceContext=UUID().uuidString; hudChoiceAt=Date(); hudPreviewReady=false
        if simulating { clearSimulation(); bluetooth.sendInfoReliable(Data([2])); tripSentKey = "" }
        if navigating { navigating=false; bluetooth.stopNavigation() }
        resetCamera()
        externalGuidance = false
        search?.cancel(); search = nil; searching = false
        directions?.cancel(); resetMapRenderer(); revision += 1
        planning = false; rendering = false; preparing = true; guidanceRequested = false
        plannedRoute = nil; route = nil; geometry = nil
        destination = item
        destinationName = item.name ?? "Điểm đến"
        destinationAddress = Self.address(of: item)
        if let session=hudSearchSession, !beginHUDBackground() {
            preparing=false; status="Mở HUD Connect rồi thử chọn lại địa điểm."
            sendHUDSearch(session,phase:3,index:0,total:0,text:status); return
        }
        if let session=hudSearchSession {
            locations.allowsBackgroundLocationUpdates=true
            locations.showsBackgroundLocationIndicator=true
            HUDDiagnostics.record("HUD destination prepare: gpsAge=\(latest.map { Int(abs($0.timestamp.timeIntervalSinceNow)) } ?? -1); authorization=\(locations.authorizationStatus.rawValue); appState=\(UIApplication.shared.applicationState.rawValue)")
            sendHUDSearch(session,phase:6,index:0,total:0,text:"Đang lấy vị trí và tính tuyến…")
            hudPreparationTimer=Timer.scheduledTimer(withTimeInterval:300,repeats:false) { [weak self] _ in
                Task { @MainActor in
                    guard let self, !self.navigating else { return }
                    self.handleHUDSearchControl(session:session,action:0,index:0)
                    self.sendHUDSearch(session,phase:3,index:0,total:0,text:"Tuyến đã hết hạn. Hãy tìm lại điểm đến.")
                }
            }
        }
        // A route's start point need not be live: plan at once from the last good fix (up to
        // 30 min old, ~100 m) and let live GPS take over once guidance runs. This matters when
        // the HUD starts a route while the iPhone is locked and GPS cannot start right away.
        let candidates: [CLLocation] = [latest, locations.location].compactMap { $0 }
        let usable: [CLLocation] = candidates.filter { fix in
            let age: Double = abs(fix.timestamp.timeIntervalSinceNow)
            return fix.horizontalAccuracy >= 0 && fix.horizontalAccuracy <= 100 && age < 1800
        }
        let known: CLLocation? = usable.max { $0.timestamp < $1.timestamp }
        if let known, abs(known.timestamp.timeIntervalSinceNow) >= 30 {
            HUDDiagnostics.record("HUD destination prepare: using last fix, age=\(Int(abs(known.timestamp.timeIntervalSinceNow)))s")
            waitingToStart = false
            requestLocation()          // refresh in the background if iOS allows it
            plan(from: known); return
        }
        let backgroundNoGPS = UIApplication.shared.applicationState != .active
            && locations.authorizationStatus != .authorizedAlways
        let latestFresh: Bool = latest.map { abs($0.timestamp.timeIntervalSinceNow) < 30 } ?? false
        if !latestFresh, backgroundNoGPS, let session=hudSearchSession {
            // iOS will not start GPS from the background with "When In Use": say so now instead of waiting.
            preparing=false; hudPreviewReady=false
            status=Self.alwaysHint
            endHUDPreparationLocation()
            sendHUDSearch(session,phase:3,index:0,total:0,text:status)
            finishHUDBackgroundIfIdle()
            return
        }
        guard let latest, abs(latest.timestamp.timeIntervalSinceNow) < 30 else {
            waitingToStart = true
            status = "Đang lấy vị trí mới; có GPS sẽ tự tính tuyến"
            if let session=hudSearchSession {
                hudGPSWaitTimer=Timer.scheduledTimer(withTimeInterval:12,repeats:false) { [weak self] _ in
                    Task { @MainActor in
                        guard let self,self.waitingToStart,self.hudSearchSession==session else { return }
                        self.waitingToStart=false; self.preparing=false; self.hudPreviewReady=false
                        self.status="Chưa lấy được GPS. Mở HUD Connect trên iPhone rồi thử lại."
                        self.endHUDPreparationLocation()
                        self.sendHUDSearch(session,phase:3,index:0,total:0,text:self.status)
                        self.finishHUDBackgroundIfIdle()
                    }
                }
            }
            requestLocation(); return
        }
        waitingToStart = false
        plan(from: latest)
    }
    static let alwaysHint = "Chưa lấy được vị trí khi iPhone khóa. Mở HUD Connect, hoặc vào Cài đặt › HUD Connect › Vị trí › Luôn luôn."

    func beginGuidance() {
        guard route != nil, !preparing, !navigating, bluetooth.ready else { return }
        if UIApplication.shared.applicationState != .active && locations.authorizationStatus != .authorizedAlways {
            // Guidance still starts, but live GPS needs the app opened once or "Always".
            HUDDiagnostics.record("HUD guidance: started in background without Always permission")
            if let session=hudSearchSession { sendHUDSearch(session,phase:6,index:0,total:0,text:"GPS sẽ chạy khi mở HUD Connect. Bật vị trí “Luôn luôn” để không cần mở.") }
        }
        guidanceRequested = true; navigating = true; loggedFirstFrame = false
        hudPreparationTimer?.invalidate(); hudPreparationTimer=nil
        updateHUDLocationActivity()   // navigating: background GPS on and running, even if started from the HUD
        HUDDiagnostics.record("HUD guidance: started; appState=\(UIApplication.shared.applicationState.rawValue); allowsBackground=\(locations.allowsBackgroundLocationUpdates); auth=\(locations.authorizationStatus.rawValue)")
        status = "Đang dẫn đường · tuyến \(transport.lowercased())"
        if let coordinate = destination?.placemark.coordinate {
            let place = SavedPlace(name: destinationName, address: destinationAddress, latitude: coordinate.latitude, longitude: coordinate.longitude)
            recentPlaces.removeAll { $0.id == place.id }; recentPlaces.insert(place, at: 0)
            recentPlaces = Array(recentPlaces.prefix(5))
            if let data = try? JSONEncoder().encode(recentPlaces) { UserDefaults.standard.set(data, forKey: "hudRecentPlaces") }
        }
        publishHUDHistory()
        if let route { startRouteSupportServices(for: route) }
        if let latest { updateProgress(latest) }
        lastRender = .distantPast; renderIfNeeded()
    }

    func beginSimulation() {
        guard canSimulate, route != nil, !preparing, !planning, !navigating, bluetooth.ready else { return }
        hudPreparationTimer?.invalidate(); hudPreparationTimer = nil
        hudSearchSession = nil; hudPreviewReady = false; hudChoiceContext = UUID().uuidString
        resetCamera()
        progress = 0; segment = 0
        simulationTickAt = ProcessInfo.processInfo.systemUptime - 0.25
        simulationSpeedSentAt = 0
        simulating = true; navigating = true; loggedFirstFrame = false
        status = "Đang chạy thử"
        updateHUDLocationActivity()
        advanceSimulation(starting: true)
        publishHUDHistory()
        if let route { startRouteSupportServices(for: route) }
        tripSentKey = ""
        sendRideInfo()
        lastRender = .distantPast
        renderIfNeeded()
        HUDDiagnostics.record("HUD route simulation: started")
    }

    func advanceSimulation(starting: Bool = false) {
        guard simulating, let geometry, let total = geometry.cumulative.last else { return }
        let uptime = ProcessInfo.processInfo.systemUptime
        let elapsed = uptime - simulationTickAt
        guard starting || elapsed >= 0.08 else { return }
        simulationTickAt = uptime
        if simulationFinished { sendSimulationSpeed(0, at: uptime); return }
        // Bound the step after suspension so a paused iPhone cannot skip through the route.
        let travelled = starting ? 0 : min(elapsed, 1) * Self.simulationSpeed * Double(simulationRate)
        let next = min(total, progress + travelled)
        guard let sample = geometry.sample(at: next) else { return }
        let coordinate = CLLocationCoordinate2D(latitude: sample.point.latitude, longitude: sample.point.longitude)
        let finished = next >= total
        let speed = finished ? 0 : Self.simulationSpeed
        simulationFix = CLLocation(coordinate: coordinate, altitude: 0, horizontalAccuracy: 1, verticalAccuracy: -1,
            course: sample.course, courseAccuracy: 1, speed: speed, speedAccuracy: 0, timestamp: Date())
        simulationCoordinate = coordinate
        progress = next; segment = sample.segment
        updateGuidanceInstruction()
        sendSimulationSpeed(speed, at: uptime, immediate: finished)
        if finished {
            simulationFinished = true
            status = "Đã chạy thử xong"
            instruction = "Đã đến nơi"
        }
    }

    func sendSimulationSpeed(_ metresPerSecond: Double, at uptime: TimeInterval, immediate: Bool = false) {
        if (immediate || uptime - simulationSpeedSentAt >= 0.5), bluetooth.sendSpeed(metresPerSecond * 3.6) {
            simulationSpeedSentAt = uptime
        }
    }

    func clearSimulation() {
        guard simulating else { return }
        simulating = false; simulationFinished = false
        simulationFix = nil; simulationCoordinate = nil
        bluetooth.sendSpeedReliable(latestSpeed)
        HUDDiagnostics.record("HUD route simulation: stopped")
    }
    func changeTransport() {
        // Ignore the change made by the walking->car fallback itself.
        if transportFallback { transportFallback = false; return }
        guard !navigating, let destination else { return }
        prepare(to: destination)
    }
    func plan(from location: CLLocation) {
        guard !planning, let destination else { return }
        stopRouteSupportServices(sendClear: false)
        resetMapRenderer()
        planning = true; preparing = !navigating; lastPlan = Date(); revision += 1
        let token = revision
        let request = MKDirections.Request()
        request.source = MKMapItem(placemark: MKPlacemark(coordinate: location.coordinate))
        request.destination = destination
        switch transport {
        case "Đi bộ":
            request.transportType = .walking
        case "Xe máy":
            request.transportType = .automobile
            request.highwayPreference = .avoid
            request.tollPreference = .avoid
        default:
            request.transportType = .automobile
            request.highwayPreference = .any
            request.tollPreference = .any
        }
        let operation = MKDirections(request: request)
        directions = operation
        status = navigating ? "Đang tính lại tuyến…" : "Đang tính tuyến…"
        if let session=hudSearchSession { sendHUDSearch(session,phase:6,index:0,total:0,text:status) }
        print("HUD route: planning started")
        operation.calculate { [weak self] response, error in
            Task { @MainActor in
                guard let self, token == self.revision else { return }
                defer { self.finishHUDBackgroundIfIdle() }
                HUDDiagnostics.record("HUD route result: routes=\(response?.routes.count ?? 0); errorDomain=\((error as NSError?)?.domain ?? "none"); errorCode=\((error as NSError?)?.code ?? 0)")
                self.planning = false
                self.preparing = false
                if response?.routes.first == nil, request.transportType == .walking {
                    // Apple Maps has no walking directions in many places: fall back to the motorcycle route.
                    HUDDiagnostics.record("HUD route: walking unavailable, retrying by motorcycle")
                    self.transportFallback = true; self.transport = "Xe máy"
                    self.plan(from: location)
                    self.status = "Không có tuyến đi bộ ở đây · dùng tuyến xe máy"
                    return
                }
                if response?.routes.first == nil, self.transport == "Xe máy" {
                    // Fall back to unrestricted automobile routing if avoiding highways/tolls yields no route.
                    HUDDiagnostics.record("HUD route: motorcycle-avoid route unavailable, retrying by car")
                    self.transportFallback = true; self.transport = "Ô tô"
                    self.plan(from: location)
                    self.status = "Không tránh được cao tốc ở đây · dùng tuyến ô tô"
                    return
                }
                guard let route = response?.routes.first else {
                    print("HUD route: planning failed, code=\((error as NSError?)?.code ?? -1)")
                    self.status = error?.localizedDescription ?? "Không tìm được tuyến ở khu vực này"
                    // Do not keep broadcasting the old route after rerouting failed.
                    self.route = nil; self.geometry = nil; self.plannedRoute = nil
                    self.endHUDPreparationLocation()
                    if let session=self.hudSearchSession { self.sendHUDSearch(session, phase: 3, index: 0, total: 0, text: self.status) }
                    return
                }
                print("HUD route: ready, points=\(route.polyline.pointCount), steps=\(route.steps.count)")
                let coordinates = (0..<route.polyline.pointCount).map { route.polyline.points()[$0].coordinate }
                let geometry = RouteProgress(points: coordinates.map { GeoPoint($0.latitude, $0.longitude) })
                self.route = route; self.geometry = geometry; self.plannedRoute = route
                self.rebuildCachedRoutePath()
                self.steps = []
                var lastSegment = 0
                // An MKRoute step's instruction happens at the END of its polyline ("in 200 m,
                // turn left"). The turn angle there comes from the geometry: heading into the
                // end of this step versus heading out along the next one.
                let usable = route.steps.filter { $0.distance > 1 && !$0.instructions.isEmpty && $0.polyline.pointCount > 0 }
                var logged = 0
                for (index, step) in usable.enumerated() {
                    let points = (0..<step.polyline.pointCount).map { step.polyline.points()[$0].coordinate }
                    let coordinate = points[points.count - 1]
                    var turn: Double?
                    if index + 1 < usable.count {
                        let next = usable[index + 1].polyline
                        let after = (0..<next.pointCount).map { next.points()[$0].coordinate }
                        turn = Maneuver.turnAngle(into: points, outOf: after)
                    }
                    let code = Maneuver.classify(step.instructions, turn: turn, last: index + 1 == usable.count)
                    if logged < 12 {   // real Apple Maps wording, to refine the keywords later
                        HUDDiagnostics.record("HUD step: maneuver=\(code); turn=\(turn.map { Int($0) } ?? 999); text=\(step.instructions)")
                        logged += 1
                    }
                    if let projected = geometry.project(GeoPoint(coordinate.latitude, coordinate.longitude), startingAt: lastSegment) {
                        self.steps.append(HUDRouteStep(end: projected.metres, text: step.instructions, maneuver: UInt8(code)))
                        lastSegment = projected.segment
                    }
                }
                self.progress = 0; self.segment = 0
                if self.guidanceRequested {
                    self.navigating = true
                    self.status = "Đang dẫn đường · tuyến \(self.transport.lowercased())"
                    self.updateProgress(location); self.lastRender = .distantPast; self.renderIfNeeded()
                } else {
                    self.status = "Sẵn sàng bắt đầu"
                    self.hudPreviewReady = self.hudSearchSession != nil
                    if let session=self.hudSearchSession { self.sendHUDSearch(session, phase: self.hudSelectionFromAI ? 5 : 2, index: 0, total: 0, text: "\(self.destinationName)\n\(self.tripSummary)\(self.rainLikely ? "\n\(self.rainForecast) · mang áo mưa" : "")") }
                }
            }
        }
    }
    func updateProgress(_ location: CLLocation) {
        guard let geometry,
              let match = geometry.project(GeoPoint(location.coordinate.latitude, location.coordinate.longitude), startingAt: max(0, segment - 3)) else { return }
        if match.error > 70 {
            status = "Bạn đang lệch tuyến"
            if Date().timeIntervalSince(lastPlan) > 30 { plan(from: location) }
            return
        }
        segment = match.segment; progress = match.metres
        updateGuidanceInstruction()
        if let destination,
           location.distance(from: CLLocation(latitude: destination.placemark.coordinate.latitude,
                                              longitude: destination.placemark.coordinate.longitude)) < 20,
           (geometry.cumulative.last ?? 0) - progress < 40 {
            status = "Đã đến điểm đến"; instruction = "Đã đến nơi"
        }
    }

    func updateGuidanceInstruction() {
        let upcoming = HUDRouteStep.upcoming(in: steps, progress: progress)
        let text = upcoming.first?.text ?? "Đến gần điểm đến"
        let maneuver = upcoming.first.map { Int($0.maneuver) } ?? Maneuver.arrive
        if instruction != text { instruction = text }
        if currentManeuver != maneuver { currentManeuver = maneuver }
        if followingTurn != upcoming.following { followingTurn = upcoming.following }
    }
}

final class MapLinkRedirectGuard: NSObject, URLSessionTaskDelegate {
    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(request.url.map { MapShare.allowed($0) } == true ? request : nil)
    }
}
