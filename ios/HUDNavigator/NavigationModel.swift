import Foundation
import MapKit
import CoreLocation
import UIKit
import Combine
import UserNotifications

@MainActor final class NavigationModel: NSObject, ObservableObject, @preconcurrency CLLocationManagerDelegate {
    @Published var results: [MKMapItem] = []
    @Published var status = "Cho phép vị trí để tìm đường"
    @Published var navigating = false
    @Published var simulating = false
    @Published var simulationFinished = false
    @Published var simulationCoordinate: CLLocationCoordinate2D?
    @Published var simulationRate = 1
    @Published var followingTurn: HUDFollowingTurn?
    @Published var preview: UIImage?
    @Published var instruction = "Chưa bắt đầu dẫn đường"
    @Published var transport = "Xe máy"
    @Published var gpsStatus = "Đang chờ vị trí iPhone"
    @Published var backgroundGPS=UserDefaults.standard.object(forKey:"hudBackgroundGPS") as? Bool ?? true
    var hudLocationActivity: CLBackgroundActivitySession?
    var hudGPSWaitTimer: Timer?
    /// iOS location permission is "Always": GPS may be started from the background, e.g. when
    /// a route is started by voice on the HUD while the iPhone is locked.
    @Published var locationAlways = false

    /// Keep a Core Location background activity while the connected HUD needs to start a
    /// search or route with the iPhone locked.  iOS requires that this session is created
    /// while the app is foregrounded; it then keeps GPS/MapKit available after lock.
    func updateHUDLocationActivity() {
        let authorization=locations.authorizationStatus
        let authorized=authorization == .authorizedAlways || authorization == .authorizedWhenInUse
        locationAlways=authorization == .authorizedAlways
        if backgroundGPS && bluetooth.ready && authorized {
            if hudLocationActivity == nil && UIApplication.shared.applicationState == .active {
                hudLocationActivity=CLBackgroundActivitySession()
                HUDDiagnostics.record("HUD location activity: started in foreground")
            }
        } else if hudLocationActivity != nil {
            hudLocationActivity?.invalidate(); hudLocationActivity=nil
            HUDDiagnostics.record("HUD location activity: stopped")
        }
        locations.desiredAccuracy=kCLLocationAccuracyBestForNavigation
        locations.distanceFilter=kCLDistanceFilterNone
        let needsBackgroundLocation=navigating || preparing || waitingToStart || hudSearchSession != nil || hudLocationActivity != nil
        locations.allowsBackgroundLocationUpdates=needsBackgroundLocation
        locations.showsBackgroundLocationIndicator=needsBackgroundLocation
        if authorized { locations.startUpdatingLocation() }
    }

    func saveBackgroundGPS() {
        UserDefaults.standard.set(backgroundGPS,forKey:"hudBackgroundGPS")
        updateHUDLocationActivity()
    }
    @Published var locationDenied = false
    @Published var currentCoordinate: CLLocationCoordinate2D?
    @Published var externalGuidance = false
    @Published var importVersion = 0
    @Published var importQuery = ""
    @Published var importStatus = ""
    @Published var importing = false
    @Published var searching = false
    @Published var preparing = false
    @Published var plannedRoute: MKRoute?
    @Published var destinationName = ""
    @Published var destinationAddress = ""
    @Published var recentPlaces: [SavedPlace] = []
    @Published var homePlace: SavedPlace? = NavigationModel.loadPreset(forKey: "hudHomePlace")
    @Published var workPlace: SavedPlace? = NavigationModel.loadPreset(forKey: "hudWorkPlace")
    // Road safety & voice alerts
    @Published var vehicleClass: VNVehicleClass = VNVehicleClass(rawValue: UserDefaults.standard.string(forKey: "hudVehicleClass") ?? "") ?? .motorcycle
    @Published var vietnamLawEnabled: Bool = UserDefaults.standard.object(forKey: "hudVietnamLawEnabled") as? Bool ?? true
    @Published var manualSpeedLimitKmh: Int = UserDefaults.standard.object(forKey: "hudManualSpeedLimit") as? Int ?? 60
    @Published var osmSafetyEnabled: Bool = UserDefaults.standard.object(forKey: "hudOSMSafetyEnabled") as? Bool ?? true
    @Published var turnBeepEnabled: Bool = UserDefaults.standard.object(forKey: "hudTurnBeepEnabled") as? Bool ?? true
    @Published var voiceGuidanceEnabled: Bool = UserDefaults.standard.object(forKey: "hudVoiceGuidanceEnabled") as? Bool ?? true
    @Published var customHazards: [VNCustomHazard] = NavigationModel.loadCustomHazards()
    @Published var visibleMapHazards: [VNSafetyIndex.MapHazardAnnotation] = []
    @Published var visibleSpeedBadges: [VNSafetyIndex.MapSpeedBadge] = []
    @Published var activeSpeedLimitKmh: Int = 0
    @Published var activeLimitSource: VNLimitSource = .none
    @Published var upcomingCameraMetres: Int? = nil
    @Published var upcomingHazardKind: VNHazardKind = .none
    @Published var overspeeding: Bool = false
    @Published var offlineSafetySummary: String = ""
    @Published var hazardImportStatus: String = ""
    var lastMapRegion: MKCoordinateRegion?
    var lastIdleSafetyEvalAt = Date.distantPast
    var turnCueTracker = HUDTurnCueTracker()
    var safetyAlertSeq: UInt8 = 0
    var lastWarningBeepAt = Date.distantPast
    var lastHazardVoiceAt = Date.distantPast
    var lastHazardVoiceKey = ""
    var lastSafetySentAt = Date.distantPast
    var lastSafetyKey = ""
    let roadSafety = VietnamRoadSafety()
    var safetyLoadTask: Task<Void, Never>?
    var prefetchTask: Task<Void, Never>?
    let turnSpeaker = TurnVoiceSpeaker()

    static func loadCustomHazards() -> [VNCustomHazard] {
        guard let data = UserDefaults.standard.data(forKey: "hudCustomHazards") else { return [] }
        return (try? JSONDecoder().decode([VNCustomHazard].self, from: data)) ?? []
    }

    static func loadPreset(forKey key: String) -> SavedPlace? {
        guard let data = UserDefaults.standard.data(forKey: key) else { return nil }
        return try? JSONDecoder().decode(SavedPlace.self, from: data)
    }

    func setHome(_ item: MKMapItem) {
        let c = item.placemark.coordinate
        let place = SavedPlace(name: item.name ?? "Nhà", address: Self.address(of: item), latitude: c.latitude, longitude: c.longitude)
        homePlace = place
        if let data = try? JSONEncoder().encode(place) { UserDefaults.standard.set(data, forKey: "hudHomePlace") }
        publishHUDHistory()
    }

    func setWork(_ item: MKMapItem) {
        let c = item.placemark.coordinate
        let place = SavedPlace(name: item.name ?? "Công ty", address: Self.address(of: item), latitude: c.latitude, longitude: c.longitude)
        workPlace = place
        if let data = try? JSONEncoder().encode(place) { UserDefaults.standard.set(data, forKey: "hudWorkPlace") }
        publishHUDHistory()
    }

    func clearHome() {
        homePlace = nil
        UserDefaults.standard.removeObject(forKey: "hudHomePlace")
        publishHUDHistory()
    }

    func clearWork() {
        workPlace = nil
        UserDefaults.standard.removeObject(forKey: "hudWorkPlace")
        publishHUDHistory()
    }

    func findQuickPOI(_ query: String) {
        find(query)
    }
    /// Short rain outlook for the next 3 hours, e.g. "Mưa 70% lúc 17h", empty when unknown.
    /// Where the HUD link last dropped on its own: usually where the bike is parked.
    @Published var parking: ParkingSpot? = ParkingSpot.load()
    @Published var forgetAlert = UserDefaults.standard.object(forKey: "hudForgetAlert") as? Bool ?? true {
        didSet {
            UserDefaults.standard.set(forgetAlert, forKey: "hudForgetAlert")
            if forgetAlert { Self.requestAlertPermission() }
        }
    }
    @Published var rainForecast = ""
    @Published var rainLikely = false
    /// 12-byte weather packet as fetched (age field = 0); `weatherWire()` stamps the age when sending.
    var weatherPayload: Data?
    var sunriseMinute = 6 * 60, sunsetMinute = 18 * 60   // updated from the weather feed
    var weatherRetryAt = Date.distantPast
    static let weatherCacheKey = "hudWeatherCache"
    /// Last good forecast, kept across launches so the HUD still gets a temperature when the
    /// network or GPS is not available right now.
    struct WeatherCache: Codable {
        var payload: Data
        var fetchedAt: Date
        var latitude: Double, longitude: Double
        var rainForecast: String
        var rainLikely: Bool
        var sunrise: Int, sunset: Int
    }

    /// Light map only for a light HUD theme on a colour background during the day; a photo
    /// background (dark UI on the HUD) or night gives a dark map so it matches the screen.
    func mapUsesLightStyle() -> Bool {
        guard bluetooth.settings.theme >= 4, bluetooth.wallpaperBackground != true else { return false }
        let now = Calendar.current.dateComponents([.hour, .minute], from: Date())
        let minute = (now.hour ?? 12) * 60 + (now.minute ?? 0)
        return minute >= sunriseMinute && minute < sunsetMinute
    }
    var weatherFetchedAt = Date.distantPast
    var weatherLocation: CLLocation?
    var weatherLoading = false
    var weatherSentAt = Date.distantPast
    var tripSentAt = Date.distantPast
    var tripSentKey = ""
    // Distance ridden today (GPS), shown on the HUD faces.
    @Published var todayMetres = UserDefaults.standard.double(forKey: "hudTodayMetres")
    var todayKey = UserDefaults.standard.integer(forKey: "hudTodayKey")
    var distanceFix: CLLocation?
    var todaySent = -1.0
    var todaySentAt = Date.distantPast
    var guidanceRequested = false
    struct SavedPlace: Codable, Identifiable, Equatable {
        let name: String
        let address: String
        let latitude: Double
        let longitude: Double
        var id: String { "\(latitude),\(longitude)" }
        var mapItem: MKMapItem {
            let item = MKMapItem(placemark: MKPlacemark(coordinate: CLLocationCoordinate2D(latitude: latitude, longitude: longitude)))
            item.name = name; return item
        }
    }
    /// Vietnamese results often have an empty or name-only `placemark.title`,
    /// so build "số nhà đường, phường, quận, tỉnh" from the components.
    static func address(of item: MKMapItem) -> String {
        // iOS 26 moved addresses to `address`/`addressRepresentations`; the deprecated
        // placemark comes back without street components there.
        if #available(iOS 26.0, *) {
            let full = item.addressRepresentations?.fullAddress(includingRegion: false, singleLine: true)
                ?? item.address?.shortAddress ?? item.address?.fullAddress
            if var full, !full.isEmpty {
                if let name = item.name, full.hasPrefix(name + ", ") { full.removeFirst(name.count + 2) }
                if full != item.name { return full }
            }
        }
        let p = item.placemark
        let street = [p.subThoroughfare, p.thoroughfare].compactMap { $0 }.joined(separator: " ")
        var parts: [String] = []
        for part in [street, p.subLocality ?? "", p.locality ?? "", p.subAdministrativeArea ?? "", p.administrativeArea ?? ""]
            where !part.isEmpty && !parts.contains(part) && part != item.name { parts.append(part) }
        if parts.isEmpty, let title = p.title, title != item.name { return title }
        return parts.joined(separator: ", ")
    }
    /// "1,2 km" from the latest fix, or "" without GPS.
    /// Places saved by older builds have no address; look them up once from the coordinate.
    func fillRecentAddresses() async {
        guard #available(iOS 26.0, *) else { return }
        var changed = false
        for (index, place) in recentPlaces.enumerated() where place.address.isEmpty || place.address == place.name {
            let location = CLLocation(latitude: place.latitude, longitude: place.longitude)
            guard let request = MKReverseGeocodingRequest(location: location),
                  let item = try? await request.mapItems.first else { continue }
            let address = Self.address(of: item)
            guard !address.isEmpty, index < recentPlaces.count, recentPlaces[index].id == place.id else { continue }
            recentPlaces[index] = SavedPlace(name: place.name, address: address, latitude: place.latitude, longitude: place.longitude)
            changed = true
        }
        if changed, let data = try? JSONEncoder().encode(recentPlaces) { UserDefaults.standard.set(data, forKey: "hudRecentPlaces") }
    }
    func distanceText(to item: MKMapItem) -> String {
        guard let latest, let target = item.placemark.location else { return "" }
        let metres = latest.distance(from: target)
        return metres < 1000 ? "\(Int(metres.rounded())) m" : String(format: "%.1f km", metres / 1000).replacingOccurrences(of: ".", with: ",")
    }
    var tripSummary: String {
        guard let route = plannedRoute else { return "" }
        let distance = route.distance < 1000 ? "\(Int(route.distance.rounded())) m" : String(format: "%.1f km", route.distance / 1000)
        let minutes = max(1, Int(ceil(route.expectedTravelTime / 60)))
        let duration = minutes < 60 ? "\(minutes) phút" : "\(minutes / 60) giờ \(minutes % 60) phút"
        return "\(distance) · \(duration)"
    }
    let bluetooth: BluetoothLink
    let locations = CLLocationManager()
    var latest: CLLocation?
    var simulationFix: CLLocation?
    var simulationTickAt: TimeInterval = 0
    var simulationSpeedSentAt: TimeInterval = 0
    static let simulationSpeed = 10.0  // 36 km/h at 1×
    var canSimulate: Bool { (geometry?.cumulative.last ?? 0) > 0 }
    var destination: MKMapItem?
    var route: MKRoute?
    var geometry: RouteProgress?
    var steps: [HUDRouteStep] = []
    /// Maneuver code of the upcoming step (see `Maneuver`), for the app banner.
    @Published var currentManeuver = 0
    var segment = 0
    var progress = 0.0
    var lastRender = Date.distantPast
    var lastPlan = Date.distantPast
    var planning = false
    var rendering = false
    var encoding = false
    var directions: MKDirections?
    var search: MKLocalSearch?
    var snapshotter: MKMapSnapshotter?
    var tileTask: Task<Void, Never>?
    var mapRequest: UUID?
    var cachedBase: HUDMapBase?
    var lastAppleBase: HUDMapBase?
    var cachedRoutePath: CGPath?
    var snapshotLocation: CLLocation?
    var snapshotAt = Date.distantPast
    var snapshotAttemptAt = Date.distantPast
    var baseVersion = 0
    var sentBaseVersion = -1
    var sentLocation: CLLocation?
    var sentInstruction = ""
    var cameraDistance = 800.0
    var browseCenter: CLLocationCoordinate2D?
    var browseHeading = 0.0
    var cameraEpoch = 0
    var sentCameraEpoch = -1
    var markerState = HUDLocationMarkerState()
    var renderedMarker: HUDLocationMarker = .dot
    var sentMarker: HUDLocationMarker = .dot
    var latestSpeed: Double?
    struct FrameContext {
        let id: UInt32
        let base: HUDMapBase
        let center: CLLocationCoordinate2D
        let heading: Double
        let scale: Double
        let hasMotion: Bool
    }
    var frameContexts: [FrameContext] = []
    var connectionObserver: AnyCancellable?
    var timer: Timer?
    var revision = 0
    var waitingToStart = false
    var hudSearchSession: UInt32?
    var hudChoiceContext=UUID().uuidString
    var hudChoiceAt=Date.distantPast
    var hudPreviewReady=false
    var hudSelectionFromAI=false
    var hudBackgroundTask: UIBackgroundTaskIdentifier = .invalid
    var hudBackgroundEpoch=UUID()
    var mapSnapshotBackgroundTask: UIBackgroundTaskIdentifier = .invalid
    var hudPreparationTimer: Timer?
    func endHUDPreparationLocation() {
        hudPreparationTimer?.invalidate(); hudPreparationTimer=nil
        hudGPSWaitTimer?.invalidate(); hudGPSWaitTimer=nil
        updateHUDLocationActivity()   // single place that decides GPS on/off
    }
    func finishHUDBackgroundIfIdle() {
        finishHistoryDelivery()
        guard !searching, !planning, !preparing, !bluetooth.voicePending else { return }
        endHUDBackground()
    }
    func endHUDBackground() {
        hudBackgroundEpoch=UUID()
        guard hudBackgroundTask != .invalid else { return }
        let task=hudBackgroundTask; hudBackgroundTask = .invalid
        UIApplication.shared.endBackgroundTask(task)
        HUDDiagnostics.record("HUD navigation background: ended")
    }
    func endMapSnapshotBackground() {
        guard mapSnapshotBackgroundTask != .invalid else { return }
        let task = mapSnapshotBackgroundTask
        mapSnapshotBackgroundTask = .invalid
        UIApplication.shared.endBackgroundTask(task)
    }

    func cancelMapRequest() {
        mapRequest = nil
        snapshotter?.cancel()
        snapshotter = nil
        tileTask?.cancel()
        tileTask = nil
        rendering = false
        endMapSnapshotBackground()
    }
    func beginHUDBackground() -> Bool {
        endHUDBackground()
        let epoch=hudBackgroundEpoch
        hudBackgroundTask=UIApplication.shared.beginBackgroundTask(withName:"HUD destination search/route") { [weak self] in
            guard let self, self.hudBackgroundEpoch==epoch else { return }
            let session=self.hudSearchSession
            self.endHUDBackground()
            self.search?.cancel(); self.search=nil; self.searching=false
            self.directions?.cancel(); self.revision += 1
            self.planning=false; self.preparing=false; self.waitingToStart=false
            self.endHUDPreparationLocation()
            self.hudPreviewReady=false; self.hudChoiceContext=UUID().uuidString
            self.status="iOS hết thời gian xử lý nền. Mở HUD Connect rồi thử lại."
            if let session { self.sendHUDSearch(session,phase:3,index:0,total:0,text:self.status) }
            HUDDiagnostics.record("HUD navigation background: expired")
        }
        HUDDiagnostics.record("HUD navigation background: started=\(hudBackgroundTask != .invalid); appState=\(UIApplication.shared.applicationState.rawValue)")
        return hudBackgroundTask != .invalid || UIApplication.shared.applicationState != .background
    }
    var hudSearchResults: [MKMapItem] = []
    var historyObserver: AnyCancellable?
    var hudHistoryToken=UInt32.random(in:1...UInt32.max)
    var hudHistoryPlaces: [SavedPlace]=[]
    var historyBackground: UIBackgroundTaskIdentifier = .invalid
    var historyBackgroundEpoch=UUID()
    var hudSearchTask: Task<Void, Never>?
    var lastBackgroundFixLog = Date.distantPast
    var loggedFirstFrame = false
    var lastViewHeading = 0.0
    var transportFallback = false
    var forceFrame = false
    init(bluetooth: BluetoothLink) {
        self.bluetooth = bluetooth
        super.init()
        bluetooth.onMapControl = { [weak self] control in self?.handleMapControl(control) }
        loadWeatherCache()
        connectionObserver = bluetooth.$ready.dropFirst().removeDuplicates().sink { [weak self] ready in
            // @Published emits in willSet; wait until the new readiness value
            // is committed before helpers read it from BluetoothLink.
            Task { @MainActor [weak self] in
                guard let self,self.bluetooth.ready==ready else { return }
                if !ready { self.resetCamera(); self.resetMapRenderer() }
                else {
                    UNUserNotificationCenter.current().removePendingNotificationRequests(withIdentifiers: [Self.forgotID])
                    self.clearParking() // back in range of the HUD: you are at the bike
                    self.bluetooth.sendSpeed(self.simulating ? self.simulationFix.map { $0.speed * 3.6 } : self.latestSpeed)
                    self.weatherSentAt = .distantPast; self.tripSentAt = .distantPast; self.todaySentAt = .distantPast; self.todaySent = -1
                }
                self.updateHUDLocationActivity()
            }
        }
        if let data = UserDefaults.standard.data(forKey: "hudRecentPlaces"),
           let saved = try? JSONDecoder().decode([SavedPlace].self, from: data) { recentPlaces = Array(saved.prefix(5)) }
        Task { await fillRecentAddresses() }
        historyObserver=bluetooth.$voiceReady.removeDuplicates().sink { [weak self] ready in
            if ready { Task { @MainActor [weak self] in self?.publishHUDHistory() } }
        }
        bluetooth.onLinkLost = { [weak self] in Task { @MainActor in self?.hudLinkLost() } }
        if forgetAlert { Self.requestAlertPermission() }
        locations.delegate = self
        locations.desiredAccuracy = kCLLocationAccuracyBestForNavigation
        locations.distanceFilter = kCLDistanceFilterNone
        locations.activityType = .automotiveNavigation
        locations.pausesLocationUpdatesAutomatically = false
        // A background relaunch (Bluetooth restore or significant location change) must
        // bring the location session back without waiting for the app to be opened.
        DispatchQueue.main.async { [weak self] in self?.updateHUDLocationActivity() }
        timer = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
            Task { @MainActor in
                guard let self else { return }
                self.advanceSimulation()
                self.sendRideInfo()
                self.renderIfNeeded()
            }
        }
    }
    func requestLocation() {
        if locations.authorizationStatus == .denied || locations.authorizationStatus == .restricted {
            locationDenied = true; waitingToStart = false; preparing = false
            status = "Cho phép vị trí trong Cài đặt để tìm đường"
            if let session=hudSearchSession {
                sendHUDSearch(session,phase:3,index:0,total:0,text:status)
                endHUDPreparationLocation(); finishHUDBackgroundIfIdle()
            }
            return
        }
        locations.requestWhenInUseAuthorization()
        // Route planning needs a precise fix even while the HUD is away (coarse keep-alive mode).
        locations.desiredAccuracy = kCLLocationAccuracyBestForNavigation
        locations.distanceFilter = kCLDistanceFilterNone
        locations.startUpdatingLocation()
    }
    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        print("HUD GPS: authorization=\(manager.authorizationStatus.rawValue)")
        switch manager.authorizationStatus {
        case .authorizedAlways, .authorizedWhenInUse:
            locationDenied = false
            manager.startUpdatingLocation()
            updateHUDLocationActivity()
            // Ask once to upgrade to "Always" so GPS and voice keep working after iOS closes
            // the app; iOS shows its own prompt at a moment it chooses.
            if manager.authorizationStatus == .authorizedWhenInUse
                && !UserDefaults.standard.bool(forKey:"hudAskedAlways") {
                UserDefaults.standard.set(true,forKey:"hudAskedAlways")
                manager.requestAlwaysAuthorization()
            }
            if !navigating && !preparing { status = "Đang lấy vị trí…" }
        case .denied, .restricted:
            locationDenied = true; waitingToStart = false; preparing = false
            updateHUDLocationActivity()
            status = "Bật quyền vị trí trong Cài đặt"; gpsStatus = "Chưa được phép dùng vị trí"
        default: break
        }
    }
    func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) {
        status = "Chưa lấy được GPS: \(error.localizedDescription)"
    }
    func locationManager(_ manager: CLLocationManager, didUpdateLocations fixes: [CLLocation]) {
        guard let fix = fixes.last, fix.horizontalAccuracy >= 0 else { return }
        if navigating && UIApplication.shared.applicationState != .active && Date().timeIntervalSince(lastBackgroundFixLog) > 30 {
            lastBackgroundFixLog = Date()
            HUDDiagnostics.record("HUD GPS background fix: acc=\(Int(fix.horizontalAccuracy)); age=\(Int(-fix.timestamp.timeIntervalSinceNow))")
        }
        latestSpeed = HUDWire.speedKmh(metresPerSecond: fix.speed, accuracy: fix.horizontalAccuracy,
            speedAccuracy: fix.speedAccuracy, age: fix.timestamp.timeIntervalSinceNow)
        if !simulating { bluetooth.sendSpeed(latestSpeed) }
        gpsStatus = "GPS ±\(Int(fix.horizontalAccuracy.rounded())) m"
        if locations.accuracyAuthorization == .reducedAccuracy {
            gpsStatus = "Bật Vị trí chính xác trong Cài đặt"
        }
        // Weather only needs the city, not a navigation-grade fix. It used to wait for a fix
        // within 50 m, which indoors (where the HUD is usually on the desk) never came.
        if fix.horizontalAccuracy <= 5000 { refreshWeatherIfNeeded(fix) }
        if fix.horizontalAccuracy <= 500 && activeSpeedLimitKmh == 0 && !simulating {
            refreshIdleSafety(for: fix)
        }
        guard fix.horizontalAccuracy <= 50, abs(fix.timestamp.timeIntervalSinceNow) < 30 else {
            if waitingToStart { status = "Đang chờ GPS rõ hơn · \(gpsStatus)" }
            return
        }
        latest = fix
        currentCoordinate = fix.coordinate
        warmMapSnapshotIfNeeded(from: fix)
        addTodayDistance(fix)
        if !navigating && !simulating {
            refreshIdleSafety(for: fix)
        }
        if waitingToStart {
            hudGPSWaitTimer?.invalidate(); hudGPSWaitTimer=nil
            waitingToStart = false; plan(from: fix); return
        }
        if !navigating || simulating { return }
        if externalGuidance { renderIfNeeded(); return }
        if geometry == nil && !planning && Date().timeIntervalSince(lastPlan) > 30 { plan(from: fix) }
        updateProgress(fix)
        renderIfNeeded()
    }
    // MARK: Anti-theft: parking spot and "forgot the HUD" alert

    nonisolated static let forgotID = "hud-forgot"

    nonisolated static func requestAlertPermission() {
        UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .sound]) { _, _ in }
    }

    /// The HUD dropped out of range (or was switched off). Remember where, and if it does
    /// not come back within 40 s, ask whether it was left on the bike.
    func hudLinkLost() {
        let fix = latest.flatMap { abs($0.timestamp.timeIntervalSinceNow) < 300 ? $0 : nil }
        if let coordinate = fix?.coordinate ?? currentCoordinate {
            let spot = ParkingSpot(latitude: coordinate.latitude, longitude: coordinate.longitude, savedAt: Date())
            parking = spot; spot.save()
        }
        HUDDiagnostics.record("HUD link lost: parking saved=\(parking != nil)")
        guard forgetAlert else { return }
        let content = UNMutableNotificationContent()
        content.title = "Bạn quên tháo HUD trên xe?"
        content.body = parking != nil ? "Mất kết nối với HUD. Đã lưu chỗ đỗ xe trong HUD Connect." : "Mất kết nối với HUD."
        content.sound = .default
        let request = UNNotificationRequest(identifier: Self.forgotID, content: content,
            trigger: UNTimeIntervalNotificationTrigger(timeInterval: 40, repeats: false))
        UNUserNotificationCenter.current().add(request)
    }

    func clearParking() { parking = nil; ParkingSpot.clear() }

    /// Walking route back to the bike (falls back to car where Apple has no walking data).
    /// Returns false when you are already at the spot.
    func routeToParking() -> Bool {
        guard let parking else { return false }
        if let here = currentCoordinate,
           CLLocation(latitude: here.latitude, longitude: here.longitude)
            .distance(from: CLLocation(latitude: parking.latitude, longitude: parking.longitude)) < 30 {
            importStatus = "Bạn đang ở ngay chỗ đỗ xe"
            Task { try? await Task.sleep(for: .seconds(3)); if importStatus == "Bạn đang ở ngay chỗ đỗ xe" { importStatus = "" } }
            return false
        }
        transport = "Đi bộ" // the transport picker is not on screen here, so no extra re-plan fires
        prepare(to: parking.mapItem)
        return true
    }

    func stop() {
        clearSimulation()
        stopRouteSupportServices(sendClear: true)
        endHUDBackground()
        endHUDPreparationLocation()
        hudChoiceContext=UUID().uuidString; hudPreviewReady=false; hudSearchSession=nil; hudSearchResults=[]
        resetCamera()
        externalGuidance = false
        waitingToStart = false
        guidanceRequested = false; preparing = false; plannedRoute = nil
        revision += 1; directions?.cancel(); resetMapRenderer()
        planning = false; rendering = false; navigating = false
        route = nil; geometry = nil; steps = []; preview = nil; followingTurn = nil
        // Keep the optional background location session ready for a later HUD search.
        status = "Đã dừng dẫn đường"; instruction = "Chưa bắt đầu dẫn đường"
        bluetooth.stopNavigation()
        bluetooth.sendInfoReliable(Data([2])); tripSentKey = ""
        updateHUDLocationActivity()
        publishHUDHistory()
    }
}

/// Everything the off-main renderer needs, captured on the main actor.
struct MapRenderJob: @unchecked Sendable {
    let base: HUDMapBase
    let location: CLLocation?
    let marker: HUDLocationMarker
    let viewHeading: Double
    let scale: Double
    let center: CLLocationCoordinate2D
    let motion: MapFrameMotion?
    let epoch: Int
    let baseVersion: Int
    let routePath: CGPath?
    let instruction: String
    let externalGuidance: Bool
    let revision: Int
}

struct MapFrameMotion {
    let speed: UInt16                 // tenths of a screen pixel per second
    let marker: HUDLocationMarker
    let light: Bool
    let margin: UInt8
    let previousFrame: UInt32
    let advance: Int16
}

struct ParkingSpot: Codable, Equatable {
    let latitude: Double, longitude: Double, savedAt: Date
    var coordinate: CLLocationCoordinate2D { CLLocationCoordinate2D(latitude: latitude, longitude: longitude) }
    var mapItem: MKMapItem {
        let item = MKMapItem(placemark: MKPlacemark(coordinate: coordinate)); item.name = "Chỗ đỗ xe"; return item
    }
    static func load() -> ParkingSpot? {
        UserDefaults.standard.data(forKey: "hudParking").flatMap { try? JSONDecoder().decode(ParkingSpot.self, from: $0) }
    }
    func save() { if let data = try? JSONEncoder().encode(self) { UserDefaults.standard.set(data, forKey: "hudParking") } }
    static func clear() { UserDefaults.standard.removeObject(forKey: "hudParking") }
}

/// Turn icons shared with the HUD (byte in the trip message). Mirrors the Apple Maps set.
enum Maneuver {
    static let straight = 0, left = 1, right = 2, slightLeft = 3, slightRight = 4, uTurn = 5, arrive = 6
    static let sharpLeft = 7, sharpRight = 8, keepLeft = 9, keepRight = 10, merge = 11
    static let rampLeft = 12, rampRight = 13, roundaboutStraight = 14, roundaboutLeft = 15, roundaboutRight = 16, ferry = 17

    static func bearing(_ a: CLLocationCoordinate2D, _ b: CLLocationCoordinate2D) -> Double {
        let p1 = a.latitude * .pi / 180, p2 = b.latitude * .pi / 180, dl = (b.longitude - a.longitude) * .pi / 180
        let y = sin(dl) * cos(p2), x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl)
        return (atan2(y, x) * 180 / .pi + 360).truncatingRemainder(dividingBy: 360)
    }
    /// Point about `metres` along a polyline from its start (or from its end when `backwards`).
    static func point(along points: [CLLocationCoordinate2D], metres: Double, backwards: Bool) -> CLLocationCoordinate2D? {
        let path = backwards ? Array(points.reversed()) : points
        guard path.count >= 2 else { return nil }
        var walked = 0.0
        for i in 1..<path.count {
            walked += CLLocation(latitude: path[i-1].latitude, longitude: path[i-1].longitude)
                .distance(from: CLLocation(latitude: path[i].latitude, longitude: path[i].longitude))
            if walked >= metres { return path[i] }
        }
        return path.last
    }
    /// Signed turn in degrees at the joint (positive = right), from ~25 m either side.
    static func turnAngle(into before: [CLLocationCoordinate2D], outOf after: [CLLocationCoordinate2D]) -> Double? {
        guard let joint = before.last, let back = point(along: before, metres: 25, backwards: true),
              let ahead = point(along: after, metres: 25, backwards: false) else { return nil }
        var turn = bearing(joint, ahead) - bearing(back, joint)
        while turn > 180 { turn -= 360 }
        while turn <= -180 { turn += 360 }
        return turn
    }
    static func classify(_ instruction: String, turn: Double?, last: Bool) -> Int {
        let t = instruction.lowercased()
        func has(_ words: String...) -> Bool { words.contains { t.contains($0) } }
        let textLeft = has("trái", "left"), textRight = has("phải", "right")
        let side: Int? = turn.map { $0 < 0 ? -1 : 1 } ?? (textLeft ? -1 : textRight ? 1 : nil)
        if last || has("điểm đến", "đích", "đã đến", "arrive", "destination") { return arrive }
        if has("phà", "ferry") { return ferry }
        if has("vòng xuyến", "bùng binh", "vòng xoay", "roundabout", "rotary") {
            if let turn, abs(turn) < 35 { return roundaboutStraight }
            if let s = side { return s < 0 ? roundaboutLeft : roundaboutRight }
            return roundaboutStraight
        }
        if has("quay đầu", "quay lại", "u-turn", "make a u") { return uTurn }
        if has("nhập vào", "nhập làn", "hợp nhất", "merge") { return merge }
        if has("lối ra", "lối vào", "đường dẫn", "đường nhánh", "nhánh", "exit", "ramp") {
            return (side ?? 1) < 0 ? rampLeft : rampRight
        }
        if has("giữ bên", "đi về bên", "giữ làn", "keep", "fork") {
            return textLeft ? keepLeft : textRight ? keepRight : (side ?? 1) < 0 ? keepLeft : keepRight
        }
        if let turn {
            let a = abs(turn), l = turn < 0
            if a < 20 { return straight }
            if a < 45 { return l ? slightLeft : slightRight }
            if a < 135 { return l ? left : right }
            if a < 165 { return l ? sharpLeft : sharpRight }
            return uTurn
        }
        // No geometry: fall back to the wording.
        let slight = has("chếch", "hơi", "slight"), sharp = has("gắt", "ngoặt", "sharp")
        if textLeft { return slight ? slightLeft : sharp ? sharpLeft : left }
        if textRight { return slight ? slightRight : sharp ? sharpRight : right }
        return straight
    }
}

/// MKLocalSearchCompleter as a single async call (first result batch, 4 s timeout).
@MainActor final class OneShotCompleter: NSObject, MKLocalSearchCompleterDelegate {
    let completer = MKLocalSearchCompleter()
    var continuation: CheckedContinuation<[MKLocalSearchCompletion], Never>?
    func results(for query: String, near: CLLocationCoordinate2D?) async -> [MKLocalSearchCompletion] {
        completer.delegate = self
        completer.resultTypes = [.address, .pointOfInterest]
        if let near { completer.region = MKCoordinateRegion(center: near, latitudinalMeters: 50_000, longitudinalMeters: 50_000) }
        return await withCheckedContinuation { continuation in
            self.continuation = continuation
            completer.queryFragment = query
            Task { @MainActor [weak self] in
                try? await Task.sleep(for: .seconds(4)); self?.finish([])
            }
        }
    }
    func finish(_ results: [MKLocalSearchCompletion]) {
        continuation?.resume(returning: results); continuation = nil
        completer.cancel()
    }
    nonisolated func completerDidUpdateResults(_ completer: MKLocalSearchCompleter) {
        MainActor.assumeIsolated { self.finish(completer.results) }
    }
    nonisolated func completer(_ completer: MKLocalSearchCompleter, didFailWithError error: Error) {
        MainActor.assumeIsolated { self.finish([]) }
    }
}
