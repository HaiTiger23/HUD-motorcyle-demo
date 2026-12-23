import AVFoundation
import Combine
import CoreLocation
import EventKit
import Foundation
import UIKit
import UserNotifications

struct HUDVideo: Codable, Identifiable, Equatable {
    var id = UUID()
    var title: String
    var url: URL
}

/// The iPhone's half of the HUD's apps. The HUD asks with short commands; answers go back as HUDAppWire packets.
@MainActor final class HUDApps: NSObject, ObservableObject {
    @Published private(set) var ringing = false
    @Published private(set) var cameraShown = false
    @Published private(set) var playerShown = false
    @Published private(set) var playingTitle = ""
    @Published private(set) var searchKeySaved = false
    @Published var openInYouTubeApp: Bool = UserDefaults.standard.object(forKey: "hudOpenInYouTubeApp") as? Bool ?? true {
        didSet { UserDefaults.standard.set(openInYouTubeApp, forKey: "hudOpenInYouTubeApp") }
    }
    let player = HUDYouTubePlayer()
    @Published private(set) var cameraNote = ""
    @Published private(set) var remindersAllowed = false
    @Published private(set) var videos: [HUDVideo] = []
    @Published private(set) var videoNote = ""
    let camera = HUDCamera()

    private let bluetooth: BluetoothLink, navigation: NavigationModel
    private let store = EKEventStore()
    private var reminderIDs: [UInt32: String] = [:]
    private var token: UInt8 = UInt8.random(in: 0...255), videoToken: UInt8 = 0
    private var observers: Set<AnyCancellable> = []
    private var ringPlayer: AVAudioPlayer?, ringTimer: Timer?
    private var cameraTimer: Timer?, cameraAliveAt = Date.distantPast, framePending = false, frameAskedAt = Date.distantPast
    private var weather: (hours: [HUDAppWire.Hour], start: Date, startHour: Int, place: String, fetchedAt: Date, location: CLLocation)?
    private var weatherLoading = false
    private var listed: [HUDVideo] = [], queue: [HUDVideo] = [], queueIndex = 0, failures = 0
    private var waitingPlay: (video: Int, at: Date)?
    private static let videosKey = "hudVideos", notice = "hud-app-notice", searchKey = "youtube-data-api"

    init(bluetooth: BluetoothLink, navigation: NavigationModel) {
        self.bluetooth = bluetooth; self.navigation = navigation
        super.init()
        if let data = UserDefaults.standard.data(forKey: Self.videosKey),
           let saved = try? JSONDecoder().decode([HUDVideo].self, from: data) { videos = saved }
        listed = videos
        searchKeySaved = !RouterKey.read(Self.searchKey).isEmpty
        remindersAllowed = EKEventStore.authorizationStatus(for: .reminder) == .fullAccess
        UNUserNotificationCenter.current().delegate = self
        bluetooth.onAppCommand = { [weak self] data in
            if let command = HUDAppWire.Command(data) { self?.handle(command) }
        }
        bluetooth.$ready.removeDuplicates().sink { [weak self] ready in
            Task { @MainActor in
                guard let self else { return }
                if ready { self.sendVideos(); await self.sendReminders(); await self.sendWeather() }
                else { self.stopRinging(tellHUD: false); self.closeCamera() }
            }
        }.store(in: &observers)
        NotificationCenter.default.publisher(for: .EKEventStoreChanged).debounce(for: .seconds(1), scheduler: DispatchQueue.main)
            .sink { [weak self] _ in Task { @MainActor in await self?.sendReminders() } }.store(in: &observers)
        NotificationCenter.default.publisher(for: UIApplication.didBecomeActiveNotification).sink { [weak self] _ in
            Task { @MainActor in
                guard let self, let waiting = self.waitingPlay else { return }
                self.waitingPlay = nil
                if Date().timeIntervalSince(waiting.at) < 180 { self.start(waiting.video) }
            }
        }.store(in: &observers)
        NotificationCenter.default.publisher(for: UIApplication.didEnterBackgroundNotification).sink { [weak self] _ in
            Task { @MainActor in if self?.playerShown == true { self?.reply(.youTube, 2, "Mở lại HUD Connect để nghe tiếp") } }
        }.store(in: &observers)
        player.onEvent = { [weak self] event in self?.playerChanged(event) }
        camera.onFrame = { [weak self] jpeg in
            guard let self else { return }
            self.framePending = false
            if self.cameraTimer != nil { self.bluetooth.sendCamera(jpeg) }
        }
        camera.onPhoto = { [weak self] problem in
            self?.cameraNote = problem ?? "Đã lưu vào Ảnh"
            self?.reply(.camera, problem == nil ? 2 : 3, problem ?? "")
        }
    }

    private var inFront: Bool { UIApplication.shared.applicationState == .active }
    private func reply(_ topic: HUDAppWire.Topic, _ value: UInt8, _ text: String = "") {
        bluetooth.sendInfoReliable(HUDAppWire.state(topic, value, text, maxWrite: bluetooth.infoPayloadLimit))
    }
    private func handle(_ command: HUDAppWire.Command) {
        HUDDiagnostics.record("HUD app command: topic=\(command.topic.rawValue); action=\(command.action)")
        switch command.topic {
        case .find: command.action == 1 ? startRinging() : stopRinging(tellHUD: true)
        case .camera: handleCamera(command)
        case .reminders:
            Task { if command.action == 1 { complete(command.value) }; await sendReminders() }
        case .youTube:
            handleYouTube(command)
        case .weather: Task { await sendWeather() }
        }
    }
    /// iOS lets only the app on screen use the camera or open another app; elsewhere a tap is needed.
    private func notify(_ title: String, _ body: String, sound: Bool = false) {
        let content = UNMutableNotificationContent()
        content.title = title; content.body = body
        if sound { content.sound = .default }
        UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: Self.notice, content: content, trigger: nil))
    }
    func askForNotices() { NavigationModel.requestAlertPermission() }

    // MARK: Find the iPhone

    private func startRinging() {
        ringTimer?.invalidate()
        ringTimer = Timer.scheduledTimer(withTimeInterval: 60, repeats: false) { [weak self] _ in
            Task { @MainActor in self?.stopRinging(tellHUD: true) }
        }
        let session = AVAudioSession.sharedInstance()
        // Mixing is what iOS allows an app to start from the background; .playback ignores the silent switch.
        try? session.setCategory(.playback, options: [.mixWithOthers, .duckOthers])
        try? session.setActive(true)
        if ringPlayer == nil { ringPlayer = try? AVAudioPlayer(data: Self.ringTone()) }
        ringPlayer?.numberOfLoops = -1; ringPlayer?.volume = 1; ringPlayer?.currentTime = 0
        let playing = ringPlayer?.play() ?? false
        ringing = true
        notify("iPhone ở đây", "HUD đang tìm iPhone này. Chạm để dừng chuông.", sound: true)
        HUDDiagnostics.record("HUD find: playing=\(playing)")
        reply(.find, 1)
    }
    func stopRinging(tellHUD: Bool) {
        ringTimer?.invalidate(); ringTimer = nil
        if ringing {
            ringing = false; ringPlayer?.stop()
            try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
            UNUserNotificationCenter.current().removeDeliveredNotifications(withIdentifiers: [Self.notice])
        }
        if tellHUD { reply(.find, 0) }
    }
    /// One second of WAV: three high beeps and a pause.
    private static func ringTone() -> Data {
        let rate = 22050, count = rate
        var samples = Data(capacity: count * 2)
        for i in 0..<count {
            let t = Double(i) / Double(rate), beat = t.truncatingRemainder(dividingBy: 0.22)
            let on = t < 0.66 && beat < 0.15
            let fade = min(1, min(beat, 0.15 - beat) / 0.008)
            let value = on ? Int16(30000 * fade * sin(2 * .pi * 2300 * t)) : 0
            withUnsafeBytes(of: value.littleEndian) { samples.append(contentsOf: $0) }
        }
        func le(_ value: Int, _ bytes: Int) -> Data { Data((0..<bytes).map { UInt8(truncatingIfNeeded: value >> ($0 * 8)) }) }
        var wav = Data(capacity: 44 + samples.count)
        wav.append(contentsOf: "RIFF".utf8)
        wav.append(le(36 + samples.count, 4))
        wav.append(contentsOf: "WAVEfmt ".utf8)
        wav.append(le(16, 4))
        wav.append(le(1, 2))
        wav.append(le(1, 2))
        wav.append(le(rate, 4))
        wav.append(le(rate * 2, 4))
        wav.append(le(2, 2))
        wav.append(le(16, 2))
        wav.append(contentsOf: "data".utf8)
        wav.append(le(samples.count, 4))
        wav.append(samples)
        return wav
    }

    // MARK: Camera

    private func handleCamera(_ command: HUDAppWire.Command) {
        switch command.action {
        case 0: closeCamera()
        case 1: Task { await openCamera() }
        case 2:
            guard cameraTimer != nil else { return }
            let wait = Double(min(10, command.extra))
            cameraNote = wait > 0 ? "Chụp sau \(Int(wait)) giây" : ""
            DispatchQueue.main.asyncAfter(deadline: .now() + wait) { [weak self] in
                guard let self, self.cameraTimer != nil else { return }
                self.camera.takePhoto()
            }
        case 3: if cameraTimer != nil { camera.flip() }
        default: break
        }
    }
    private func openCamera() async {
        cameraAliveAt = Date()
        guard cameraTimer == nil else { return }
        guard inFront else {
            reply(.camera, 3, "Mở HUD Connect trên iPhone")
            notify("HUD muốn mở máy ảnh", "Chạm để mở HUD Connect, hình sẽ hiện trên HUD.")
            return
        }
        guard await AVCaptureDevice.requestAccess(for: .video) else {
            reply(.camera, 3, "Cho phép máy ảnh trong Cài đặt iPhone"); return
        }
        guard cameraTimer == nil, Date().timeIntervalSince(cameraAliveAt) < 10 else { return }
        closePlayer()
        cameraNote = ""; framePending = false; cameraShown = true; bluetooth.cameraActive = true
        camera.start(); reply(.camera, 1)
        cameraTimer = Timer.scheduledTimer(withTimeInterval: 0.02, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.cameraStep() }
        }
    }
    private func cameraStep() {
        guard cameraTimer != nil else { return }
        // The HUD repeats "open" every few seconds; silence means it has left the viewfinder.
        if Date().timeIntervalSince(cameraAliveAt) > 12 || !inFront { closeCamera(); return }
        if framePending && Date().timeIntervalSince(frameAskedAt) < 2 { return }
        guard bluetooth.ready, !bluetooth.busy else { return }
        framePending = true; frameAskedAt = Date(); camera.requestFrame()
    }
    func closeCamera() {
        guard cameraTimer != nil else { return }
        cameraTimer?.invalidate(); cameraTimer = nil
        camera.stop(); cameraShown = false; bluetooth.cameraActive = false
    }
    func takePhoto() { camera.takePhoto() }

    // MARK: Reminders

    func allowReminders() async {
        remindersAllowed = (try? await store.requestFullAccessToReminders()) ?? false
        await sendReminders()
    }
    private struct Found: Sendable { let identifier: String, title: String, due: Date?, hasTime: Bool }
    private func sendReminders() async {
        guard bluetooth.ready else { return }
        guard EKEventStore.authorizationStatus(for: .reminder) == .fullAccess else {
            remindersAllowed = false; reply(.reminders, 2); return
        }
        remindersAllowed = true
        let predicate = store.predicateForIncompleteReminders(withDueDateStarting: nil, ending: nil, calendars: nil)
        let found: [Found] = await withCheckedContinuation { done in
            store.fetchReminders(matching: predicate) { list in
                done.resume(returning: (list ?? []).map { reminder in
                    let due = reminder.dueDateComponents
                    return Found(identifier: reminder.calendarItemIdentifier, title: reminder.title ?? "",
                                 due: due.flatMap { Calendar.current.date(from: $0) }, hasTime: due?.hour != nil)
                })
            }
        }
        // Dated ones first, soonest on top.
        let list = found.sorted { ($0.due ?? .distantFuture, $0.title) < ($1.due ?? .distantFuture, $1.title) }.prefix(HUDAppWire.maxItems)
        reminderIDs = Dictionary(list.map { (HUDAppWire.identifier($0.identifier), $0.identifier) }, uniquingKeysWith: { first, _ in first })
        token &+= 1
        let packets = HUDAppWire.reminders(list.map { .init(id: HUDAppWire.identifier($0.identifier), title: $0.title, due: $0.due, hasTime: $0.hasTime) },
                                           token: token, maxWrite: bluetooth.infoPayloadLimit)
        packets.forEach { bluetooth.sendInfoReliable($0) }
        reply(.reminders, 1)
    }
    private func complete(_ id: UInt32) {
        guard let identifier = reminderIDs[id], let reminder = store.calendarItem(withIdentifier: identifier) as? EKReminder else { return }
        reminder.isCompleted = true
        do { try store.save(reminder, commit: true) }
        catch { HUDDiagnostics.record("HUD reminders: save failed code=\((error as NSError).code)") }
    }

    // MARK: YouTube

    func addVideo(_ pasted: String) async -> Bool {
        guard let url = HUDAppWire.youTubeLink(pasted) else { videoNote = "Đây không phải đường dẫn YouTube"; return false }
        guard !videos.contains(where: { $0.url == url }) else { videoNote = "Video này đã có trong danh sách"; return true }
        guard videos.count < HUDAppWire.maxItems else { videoNote = "Danh sách tối đa \(HUDAppWire.maxItems) mục"; return false }
        videoNote = ""
        struct Reply: Decodable { let title: String }
        var title = url.path == "/playlist" ? "Danh sách phát" : "Video YouTube"
        var ask = URLComponents(string: "https://www.youtube.com/oembed")
        ask?.queryItems = [.init(name: "url", value: url.absoluteString), .init(name: "format", value: "json")]
        if let address = ask?.url, let (data, _) = try? await URLSession.shared.data(from: address),
           let answer = try? JSONDecoder().decode(Reply.self, from: data) { title = answer.title }
        videos.append(HUDVideo(title: title, url: url)); saveVideos()
        return true
    }
    func removeVideos(at offsets: IndexSet) { for i in offsets.sorted(by: >) { videos.remove(at: i) }; saveVideos() }
    func moveVideos(from: IndexSet, to: Int) {
        let moving = from.map { videos[$0] }
        let target = to - from.filter { $0 < to }.count
        for i in from.sorted(by: >) { videos.remove(at: i) }
        videos.insert(contentsOf: moving, at: target); saveVideos()
    }
    private func saveVideos() {
        if let data = try? JSONEncoder().encode(videos) { UserDefaults.standard.set(data, forKey: Self.videosKey) }
        show(videos)
    }
    /// The list the HUD shows: the saved videos, or the last search.
    private func show(_ list: [HUDVideo]) {
        if listed != list { listed = list }
        videoToken &+= 1; sendVideos()
    }
    private func sendVideos() {
        guard bluetooth.ready else { return }
        HUDAppWire.videos(listed.map(\.title), token: videoToken, maxWrite: bluetooth.infoPayloadLimit).forEach { bluetooth.sendInfoReliable($0) }
    }
    private func handleYouTube(_ command: HUDAppWire.Command) {
        switch command.action {
        case 1:
            let index = Int(command.extra)
            guard command.value == UInt32(videoToken), listed.indices.contains(index) else { sendVideos(); return }
            queue = listed; failures = 0
            start(index)
        case 2...4:
            guard playerShown else { reply(.youTube, 0); return }
            guard inFront else { askToOpen(); return }
            if command.action == 2 { player.toggle() } else { step(command.action == 3 ? 1 : -1) }
        default: if listed == videos { sendVideos() } else { show(videos) }
        }
    }
    private func askToOpen() {
        notify("YouTube", "Chạm để mở HUD Connect và phát nhạc.", sound: true)
        reply(.youTube, 2, "Mở HUD Connect trên iPhone để phát")
    }
    private func start(_ index: Int) {
        guard queue.indices.contains(index) else { return }
        let video = queue[index]
        if openInYouTubeApp {
            guard inFront else {
                waitingPlay = (index, Date())
                notify("Mở YouTube: " + video.title, "Chạm để mở thẳng trên app YouTube.", sound: true)
                reply(.youTube, 2, "Chạm thông báo trên iPhone để mở")
                return
            }
            closeCamera(); stopRinging(tellHUD: false)
            if playerShown {
                playerShown = false; player.close(); UIApplication.shared.isIdleTimerDisabled = false
            }
            queueIndex = index; playingTitle = video.title
            UIApplication.shared.open(video.url)
            reply(.youTube, 2, "Đang mở YouTube: " + playingTitle)
            return
        }
        guard inFront else { waitingPlay = (index, Date()); askToOpen(); return }
        closeCamera(); stopRinging(tellHUD: false)
        queueIndex = index; playingTitle = video.title; playerShown = true
        UIApplication.shared.isIdleTimerDisabled = true         // a locked phone would stop the player
        player.load(video.url)
        reply(.youTube, 2, "Đang mở: " + playingTitle)
    }
    func play(_ video: HUDVideo) { queue = videos; failures = 0; start(videos.firstIndex(of: video) ?? 0) }
    func step(_ by: Int) { if !queue.isEmpty { start((queueIndex + by + queue.count) % queue.count) } }
    func closePlayer() {
        guard playerShown else { return }
        playerShown = false; player.close(); UIApplication.shared.isIdleTimerDisabled = false
        reply(.youTube, 0)
    }
    private func playerChanged(_ event: HUDYouTubePlayer.Event) {
        guard playerShown else { return }
        switch event {
        case .playing: failures = 0; reply(.youTube, 1, playingTitle)
        case .paused: if inFront { reply(.youTube, 3, playingTitle) }
        case .ended: if queue.count > 1 { step(1) } else { reply(.youTube, 3, playingTitle) }
        case .failed:
            failures += 1
            if failures < min(3, queue.count) { step(1) }       // some owners forbid embedding: try the next one
            else { closePlayer(); reply(.youTube, 4, "Không phát được video này") }
        }
    }

    // MARK: YouTube search

    func saveSearchKey(_ key: String) {
        let clean = key.trimmingCharacters(in: .whitespacesAndNewlines)
        if clean.isEmpty { RouterKey.delete(Self.searchKey) } else { _ = RouterKey.save(clean, endpoint: Self.searchKey) }
        searchKeySaved = !RouterKey.read(Self.searchKey).isEmpty
    }
    /// Words spoken to the HUD (or typed in the app); the results replace the list on the HUD.
    func searchYouTube(_ words: String) async {
        func problem(_ text: String) { videoNote = text; reply(.youTube, 4, text) }
        var found: [HUDYouTubeSearch.Result]?
        var hadNetwork = false

        let savedKey = RouterKey.read(Self.searchKey)
        if !savedKey.isEmpty,
           let request = HUDYouTubeSearch.request(words, key: savedKey, bundle: Bundle.main.bundleIdentifier ?? "") {
            if let (data, response) = try? await URLSession.shared.data(for: request) {
                hadNetwork = true
                let code = (response as? HTTPURLResponse)?.statusCode ?? 0
                if code == 200, let parsed = HUDYouTubeSearch.parse(data), !parsed.isEmpty {
                    found = parsed
                } else {
                    HUDDiagnostics.record("HUD YouTube API search failed: status=\(code), falling back to web")
                }
            }
        }

        if found == nil, let webReq = HUDYouTubeSearch.webSearchRequest(words) {
            if let (data, response) = try? await URLSession.shared.data(for: webReq) {
                hadNetwork = true
                let code = (response as? HTTPURLResponse)?.statusCode ?? 0
                if code == 200, let parsed = HUDYouTubeSearch.parseWebSearch(data, limit: HUDAppWire.maxItems) {
                    found = parsed
                } else {
                    HUDDiagnostics.record("HUD YouTube web search failed: status=\(code)")
                }
            }
        }

        guard hadNetwork else { problem("Không có mạng để tìm"); return }
        guard let found else { problem("YouTube chưa trả lời, thử lại"); return }
        guard !found.isEmpty else { problem("Không tìm thấy bài này"); return }
        videoNote = ""
        show(found.map { HUDVideo(title: $0.title, url: $0.url) })
        let hint = openInYouTubeApp ? "Chọn bài để mở YouTube" : "Chọn bài để phát"
        reply(.youTube, playerShown ? (player.playing ? 1 : 3) : 2, playerShown ? playingTitle : hint)
    }

    // MARK: Hourly weather

    private func sendWeather() async {
        guard let here = navigation.weatherAnchor() else { return }
        if weather == nil || Date().timeIntervalSince(weather!.fetchedAt) > 1800 || here.distance(from: weather!.location) > 5000 { await loadWeather(here) }
        guard bluetooth.ready, let weather else { return }
        let minutes = Int(Date().timeIntervalSince(weather.start) / 60)
        if let data = HUDAppWire.weather(weather.hours, startHour: weather.startHour, minutes: minutes,
                                         place: weather.place, maxWrite: bluetooth.infoPayloadLimit) { bluetooth.sendInfoReliable(data) }
    }
    private func loadWeather(_ here: CLLocation) async {
        guard !weatherLoading else { return }
        weatherLoading = true; defer { weatherLoading = false }
        struct Reply: Decodable {
            struct Hourly: Decodable {
                let time: [Double], temperature_2m: [Double?], precipitation_probability: [Int?], weather_code: [Int?], is_day: [Int?]
            }
            let utc_offset_seconds: Int, hourly: Hourly
        }
        // Three decimals (about 100 m) are plenty for a forecast.
        let address = String(format: "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f", here.coordinate.latitude, here.coordinate.longitude)
            + "&hourly=temperature_2m,precipitation_probability,weather_code,is_day&forecast_hours=24&timeformat=unixtime&timezone=auto"
        guard let url = URL(string: address), let (data, _) = try? await URLSession.shared.data(from: url),
              let reply = try? JSONDecoder().decode(Reply.self, from: data), let first = reply.hourly.time.first else {
            HUDDiagnostics.record("HUD hourly weather: fetch failed"); return
        }
        let hourly = reply.hourly
        let count = [hourly.time.count, hourly.temperature_2m.count, hourly.precipitation_probability.count, hourly.weather_code.count, hourly.is_day.count].min() ?? 0
        let hours = (0..<count).map { i in
            HUDAppWire.Hour(temperature: hourly.temperature_2m[i] ?? 0, rain: hourly.precipitation_probability[i] ?? 0,
                            code: hourly.weather_code[i] ?? 3, isDay: hourly.is_day[i] != 0)
        }
        let local = Int(first) + reply.utc_offset_seconds
        let mark = try? await CLGeocoder().reverseGeocodeLocation(here, preferredLocale: Locale(identifier: "vi_VN")).first
        weather = (hours, Date(timeIntervalSince1970: first), (local / 3600 % 24 + 24) % 24,
                   mark?.subLocality ?? mark?.locality ?? mark?.administrativeArea ?? "", Date(), here)
    }
}

extension HUDApps: @preconcurrency UNUserNotificationCenterDelegate {
    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification,
                                withCompletionHandler done: @escaping (UNNotificationPresentationOptions) -> Void) {
        done(notification.request.identifier == Self.notice && ringing ? [] : [.banner, .sound])
    }
    func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
                                withCompletionHandler done: @escaping () -> Void) {
        if response.notification.request.identifier == Self.notice {
            if ringing { stopRinging(tellHUD: true) }
        }
        done()
    }
}
