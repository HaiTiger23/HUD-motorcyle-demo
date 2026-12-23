import Foundation
import XCTest
@testable import HUDNavCore

final class HUDNavCoreTests: XCTestCase {
    private let start = GeoPoint(10.0, 106.0)
    private let end = GeoPoint(10.001, 106.0)

    func testWireCRC32AndFragmentation() {
        XCTAssertEqual(HUDWire.crc32(Data("123456789".utf8)), 0xcbf43926)
        let bytes = Data((0..<5000).map { UInt8(truncatingIfNeeded: $0) })
        for mtu in [20, 64, 244, 512] {
            let packets = HUDWire.packets(jpeg: bytes, id: 123, maxWrite: mtu)
            XCTAssertNotNil(packets)
            guard let packets else { continue }
            XCTAssertTrue(packets.allSatisfy { $0.count <= min(mtu, 244) })
            XCTAssertEqual(packets.dropFirst().dropLast().reduce(Data()) { $0 + $1.dropFirst(9) }, bytes)
            XCTAssertEqual(packets.first?.count, 13)
            XCTAssertEqual(packets.last, Data([3, 123, 0, 0, 0]))
        }
        XCTAssertNil(HUDWire.packets(jpeg: Data(), id: 1, maxWrite: 244))
        XCTAssertNil(HUDWire.packets(jpeg: Data(count: 50000), id: 1, maxWrite: 244))
    }

    func testMotionHeaderEncoding() {
        let header = HUDWire.motionHeader(
            id: 0x12345678,
            pixelsPerSecond: 300,
            marker: .arrow,
            light: true,
            margin: 48,
            previousFrame: 0x12345677,
            advance: -20
        )
        XCTAssertEqual(header, Data([7, 0x78, 0x56, 0x34, 0x12, 0x2c, 1, 3, 48, 0x77, 0x56, 0x34, 0x12, 0xec, 0xff]))
    }

    func testRouteProjectionAndReplay() {
        let route = RouteProgress(points: [start, end, GeoPoint(10.001, 106.001)])
        let halfway = route.project(GeoPoint(10.0005, 106.00001))
        XCTAssertNotNil(halfway)
        if let halfway {
            XCTAssertLessThan(abs(halfway.metres - 55.6), 1)
            XCTAssertLessThan(halfway.error, 2)
            XCTAssertEqual(halfway.segment, 0)
        }
        XCTAssertGreaterThan(route.project(GeoPoint(10.002, 106))?.error ?? 0, 100)
        XCTAssertNil(RouteProgress(points: []).project(start))

        let replayRoute = RouteProgress(points: [start, start, end, GeoPoint(10.001, 106.001), GeoPoint(10.001, 106.001)])
        let departure = replayRoute.sample(at: -1)
        XCTAssertEqual(departure?.segment, 1)
        XCTAssertLessThan(abs(departure?.course ?? 999), 0.01)

        let bend = replayRoute.sample(at: replayRoute.cumulative[2])
        XCTAssertEqual(bend?.segment, 2)
        XCTAssertLessThan(abs((bend?.course ?? 0) - 90), 0.01)

        let finish = replayRoute.sample(at: 10000)
        XCTAssertEqual(finish?.segment, 2)
        XCTAssertLessThan(abs((finish?.point.longitude ?? 0) - 106.001), 0.000001)
        XCTAssertNil(RouteProgress(points: [start, start]).sample(at: 0))
    }

    func testConsecutiveTurnsAndTripEncoding() {
        let steps = [
            HUDRouteStep(end: 300, text: "Rẽ phải", maneuver: 2),
            HUDRouteStep(end: 310, text: "Đi thẳng", maneuver: 0),
            HUDRouteStep(end: 330, text: "Rẽ trái", maneuver: 1),
            HUDRouteStep(end: 350, text: "Đến nơi", maneuver: 6)
        ]
        XCTAssertNil(HUDRouteStep.upcoming(in: steps, progress: 49).following)
        let turns = HUDRouteStep.upcoming(in: steps, progress: 220)
        XCTAssertEqual(turns.first?.maneuver, 2)
        XCTAssertEqual(turns.following?.maneuver, 1)
        XCTAssertEqual(turns.following?.metresAfter, 30)
        XCTAssertNil(HUDRouteStep.upcoming(in: steps, progress: 301).following)
        XCTAssertNil(HUDRouteStep.upcoming(in: steps, progress: 325).following)

        let legacyTrip = HUDWire.trip(
            remaining: 345, toTurn: 80, etaMinute: 540, maneuver: 2,
            instruction: "Rẽ phải", following: nil, simulating: false, maxWrite: 244
        )
        XCTAssertNotNil(legacyTrip)
        XCTAssertEqual(legacyTrip.flatMap { String(data: $0.dropFirst(12), encoding: .utf8) }, "Rẽ phải")

        let replayTrip = HUDWire.trip(
            remaining: 345, toTurn: 80, etaMinute: 540, maneuver: 2,
            instruction: "Rẽ phải", following: turns.following, simulating: true, maxWrite: 20
        )
        XCTAssertNotNil(replayTrip)
        if let replayTrip {
            XCTAssertLessThanOrEqual(replayTrip.count, 20)
            XCTAssertEqual(String(data: replayTrip[12..<13], encoding: .utf8), "R")
            XCTAssertEqual(replayTrip.suffix(5), Data([0, 1, 1, 30, 0]))
        }
    }

    func testMapShareLinks() {
        let apple = MapShare.place(from: URL(string: "https://maps.apple.com/?ll=10.77,106.69&q=Test")!)
        XCTAssertEqual(apple?.latitude, 10.77)
        XCTAssertEqual(apple?.longitude, 106.69)

        let google = MapShare.place(from: URL(string: "https://www.google.com/maps/place/Test/@1,2,15z/data=!3d10.78!4d106.70")!)
        XCTAssertEqual(google?.latitude, 10.78)
        XCTAssertEqual(google?.longitude, 106.70)

        XCTAssertNil(MapShare.place(from: URL(string: "https://www.google.com/maps/@1,2,15z")!))
        XCTAssertNil(MapShare.place(from: URL(string: "https://maps.apple.com/?coordinate=999,106")!))
        XCTAssertFalse(MapShare.allowed(URL(string: "https://google.com.evil.example/maps?q=abc")!))
        XCTAssertFalse(MapShare.allowed(URL(string: "file:///maps?q=abc")!))
        XCTAssertEqual(MapShare.firstURL(in: "Tên địa điểm\nhttps://maps.app.goo.gl/abc")?.host, "maps.app.goo.gl")
        XCTAssertEqual(MapShare.place(from: URL(string: "https://www.google.com/maps/dir/?api=1&destination=10.1,106.2")!)?.latitude, 10.1)
    }

    func testGPSSpeedValidation() {
        XCTAssertEqual(HUDWire.speedKmh(metresPerSecond: 10, accuracy: 5, speedAccuracy: 0.5, age: 1), 36)
        XCTAssertEqual(HUDWire.speedKmh(metresPerSecond: 0.2, accuracy: 5, speedAccuracy: 0.5, age: 1), 0)
        XCTAssertNil(HUDWire.speedKmh(metresPerSecond: -1, accuracy: 5, speedAccuracy: 0.5, age: 1))
        XCTAssertNil(HUDWire.speedKmh(metresPerSecond: 10, accuracy: 50, speedAccuracy: 0.5, age: 1))
        XCTAssertNil(HUDWire.speedKmh(metresPerSecond: 10, accuracy: 5, speedAccuracy: -1, age: 1))
        XCTAssertNil(HUDWire.speedKmh(metresPerSecond: 10, accuracy: 5, speedAccuracy: 0.5, age: 10))
    }

    func testLocationMarkerHysteresis() {
        var marker = HUDLocationMarkerState()
        let t0 = Date(timeIntervalSinceReferenceDate: 0)
        XCTAssertEqual(marker.update(speed: 3, horizontalAccuracy: 5, course: 10, courseAccuracy: 5, age: 0, now: t0), .dot)
        XCTAssertEqual(marker.update(speed: 3, horizontalAccuracy: 5, course: 10, courseAccuracy: 5, age: 0, now: t0.addingTimeInterval(2)), .arrow)
        XCTAssertEqual(marker.update(speed: 1.5, horizontalAccuracy: 5, course: 10, courseAccuracy: 5, age: 0, now: t0.addingTimeInterval(10)), .arrow)
        XCTAssertEqual(marker.update(speed: 0.5, horizontalAccuracy: 5, course: 10, courseAccuracy: 5, age: 0, now: t0.addingTimeInterval(11)), .arrow)
        XCTAssertEqual(marker.update(speed: 0.5, horizontalAccuracy: 5, course: 10, courseAccuracy: 5, age: 0, now: t0.addingTimeInterval(14)), .dot)
        XCTAssertEqual(marker.update(speed: 3, horizontalAccuracy: 5, course: -1, courseAccuracy: -1, age: 0, now: t0.addingTimeInterval(20)), .dot)
    }

    func testMapCadence() {
        XCTAssertEqual(HUDMapCadence.headingChange(359, 1), 2)
        XCTAssertEqual(HUDMapCadence.headingChange(10, 350), 20)
        XCTAssertFalse(HUDMapCadence.refreshBase(age: 1, movement: 40, headingChange: 90))
        XCTAssertTrue(HUDMapCadence.refreshBase(age: 1.5, movement: 18, headingChange: 0))
        XCTAssertTrue(HUDMapCadence.refreshBase(age: 2, movement: 0, headingChange: 15))
        XCTAssertFalse(HUDMapCadence.refreshBase(age: 4, movement: 0, headingChange: 0))
        XCTAssertTrue(HUDMapCadence.refreshBase(age: 8, movement: 0, headingChange: 0))
        XCTAssertFalse(HUDMapCadence.sendFrame(age: 0.5, movement: 20, changed: true))
        XCTAssertTrue(HUDMapCadence.sendFrame(age: 1, movement: 2, changed: false))
        XCTAssertTrue(HUDMapCadence.sendFrame(age: 1, movement: 0, changed: true))
        XCTAssertFalse(HUDMapCadence.sendFrame(age: 4, movement: 0, changed: false))
        XCTAssertTrue(HUDMapCadence.sendFrame(age: 5, movement: 0, changed: false))
        XCTAssertFalse(HUDMapCadence.sendFrame(age: 0.8, movement: 20, changed: true, speed: 5))
        XCTAssertTrue(HUDMapCadence.sendFrame(age: 0.8, movement: 20, changed: true, speed: 10))
        XCTAssertFalse(HUDMapCadence.sendFrame(age: 0.5, movement: 20, changed: true, speed: 10))
    }

    func testMapControlPacketsAndPanInversion() {
        let pan = HUDMapControl(Data([0x80, 4, 0x78, 0x56, 0x34, 0x12, 0xce, 0xff, 40, 0]))
        XCTAssertEqual(pan?.command, .pan)
        XCTAssertEqual(pan?.frameID, 0x12345678)
        XCTAssertEqual(pan?.dx, -50)
        XCTAssertEqual(pan?.dy, 40)
        XCTAssertEqual(HUDMapControl(Data([0x80, 1, 1, 0, 0, 0, 0, 0, 0, 0]))?.command, .zoomIn)
        XCTAssertEqual(HUDMapControl(Data([0x80, 3, 1, 0, 0, 0, 0, 0, 0, 0]))?.command, .follow)
        XCTAssertNil(HUDMapControl(Data([0x80, 1, 1, 0, 0, 0, 1, 0, 0, 0])))
        XCTAssertEqual(HUDMapControl(Data([0x80, 4, 1, 0, 0, 0, 0x40, 1, 240, 0]))?.dx, 320)
        XCTAssertNil(HUDMapControl(Data([0x80, 4, 1, 0, 0, 0, 0x41, 1, 0, 0])))
        XCTAssertNil(HUDMapControl(Data([0x80, 4, 1, 0, 0, 0, 0, 0, 241, 0])))
        XCTAssertEqual(HUDMapControl(Data([0x80, 6, 1, 0, 0, 0, 0, 0, 0, 0]))?.command, .stop)
        XCTAssertNil(HUDMapControl(Data([0x80, 6, 1, 0, 0, 0, 1, 0, 0, 0])))
        XCTAssertNil(HUDMapControl(Data([0x80, 7, 1, 0, 0, 0, 0, 0, 0, 0])))
        XCTAssertNil(HUDMapControl(Data([0, 1, 0, 0, 0])))

        let northPan = HUDMapControl.mapOffset(dx: 50, dy: -20, axisX: (2, 0), axisY: (0, 2))
        XCTAssertEqual(northPan?.x, -25)
        XCTAssertEqual(northPan?.y, 10)
        let eastPan = HUDMapControl.mapOffset(dx: 50, dy: 0, axisX: (0, -2), axisY: (2, 0))
        XCTAssertEqual(eastPan?.x, 0)
        XCTAssertEqual(eastPan?.y, -25)
        XCTAssertNil(HUDMapControl.mapOffset(dx: 50, dy: 0, axisX: (0, 0), axisY: (0, 0)))
    }

    func testVoiceADPCMAndTextFragmentation() {
        let voice = Data([0xA1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0xF7, 0x07])
        XCTAssertEqual(HUDVoiceWire.decode(voice)?.samples, [0, 11, -19, 44])
        XCTAssertEqual(HUDVoiceWire.session(voice), 1)

        var invalidVoice = voice
        invalidVoice[9] = 89
        XCTAssertNil(HUDVoiceWire.decode(invalidVoice))
        XCTAssertNil(HUDVoiceWire.decode(Data(voice.dropLast())))
        invalidVoice = voice
        invalidVoice[10] = 0
        XCTAssertNil(HUDVoiceWire.decode(invalidVoice))

        let vietnamese = "Đường Việt Nam 🛵 — thử nhận dạng tiếng nói"
        let voiceText = HUDVoiceWire.text(vietnamese, session: 123, field: 2, maxWrite: 20)
        XCTAssertTrue(voiceText.allSatisfy { $0.count <= 20 && String(data: $0.dropFirst(9), encoding: .utf8) != nil })
        XCTAssertEqual(voiceText.reduce(Data()) { $0 + $1.dropFirst(9) }, Data(vietnamese.utf8))
        XCTAssertEqual(voiceText.first?[6], 0)
        XCTAssertTrue(voiceText.dropFirst().allSatisfy { $0[6] == 1 })
        XCTAssertEqual(HUDVoiceWire.bounded("a🛵", bytes: 3), "a")
        XCTAssertTrue(HUDVoiceWire.bounded("Tiếng Việt", bytes: 0).isEmpty)
    }

    func testAssistantPlanWhitelistAndToolAssembly() throws {
        if case .action(let action) = try HUDAssistantPlan.parse("{\"action\":\"music_next\"}") {
            XCTAssertEqual(action.code, 3)
            XCTAssertEqual(action.value, 3)
            XCTAssertEqual(action.packet(id: 0x12345678), Data([0x30, 0x78, 0x56, 0x34, 0x12, 3, 3, 0]))
        } else {
            XCTFail("Expected music_next action")
        }

        if case .reply(let reply) = try HUDAssistantPlan.parse("```json\n{\"reply\":\"Xin chào\"}\n```") {
            XCTAssertEqual(reply, "Xin chào")
        } else {
            XCTFail("Expected reply")
        }

        if case .destination(let destination) = try HUDAssistantPlan.parse("{\"action\":\"navigate_to\",\"query\":\"Trống Đồng Palace\"}") {
            XCTAssertEqual(destination, "Trống Đồng Palace")
        } else {
            XCTFail("Expected navigate_to destination")
        }

        let invalidPayloads = [
            "{\"action\":\"delete_all\"}",
            "{\"action\":\"set_theme\"}",
            "{\"action\":\"set_theme\",\"value\":8}",
            "{\"action\":\"set_timeout\",\"value\":45}",
            "{\"action\":\"set_face\",\"value\":true}",
            "{\"action\":\"set_face\",\"value\":1.5}",
            "{\"action\":\"show_page\",\"value\":-1}",
            "{\"action\":\"navigate_to\",\"query\":\"\"}",
            "{\"action\":\"navigate_to\",\"query\":3}",
            "{\"action\":\"music_next\",\"value\":3}",
            "{\"action\":\"music_next\",\"reply\":\"Đã đổi\"}",
            "[{\"action\":\"music_next\"}]",
            "{\"reply\":\"\"}"
        ]
        for invalid in invalidPayloads {
            XCTAssertThrowsError(try HUDAssistantPlan.parse(invalid), "Unsafe action accepted: \(invalid)")
        }

        XCTAssertEqual(HUDAssistantAction.make("set_timeout", value: 0)?.value, 0)
        XCTAssertEqual(HUDAssistantAction.make("set_face", value: 8)?.value, 8)
        XCTAssertNil(HUDAssistantAction.make("set_face", value: 10))

        var toolAssembly = HUDToolAssembly(id: 1)
        let split = Array("ẽ".utf8)
        XCTAssertNil(try toolAssembly.feed(Data([0xB0, 1, 0, 0, 0, 0, 0, 0, 0, split[0]])))
        let assembled = try toolAssembly.feed(Data([0xB0, 1, 0, 0, 0, 0, 1, 0, 1, split[1], split[2]]))
        XCTAssertEqual(assembled?.text, "ẽ")
        XCTAssertEqual(assembled?.success, true)

        let invalidFragments = [
            Data([0xB0, 2, 0, 0, 0, 0, 0, 0, 1]),
            Data([0xB0, 1, 0, 0, 0, 0, 1, 0, 1]),
            Data([0xB0, 1, 0, 0, 0, 0, 0, 0, 1, 0xe1])
        ]
        for invalid in invalidFragments {
            var assembly = HUDToolAssembly(id: 1)
            XCTAssertThrowsError(try assembly.feed(invalid))
        }
    }

    func testSpeakerADPCMQuantizerCarry() {
        var playback = HUDVoiceWire.playback([100, -100, 100], id: 1, sequence: 0)
        XCTAssertNotNil(playback)
        if var p = playback {
            XCTAssertEqual(p[0], 0x41)
            XCTAssertEqual(p.count, 13)
            XCTAssertEqual(p[12], 0x2f)
            p[0] = 0xA1
            XCTAssertEqual(HUDVoiceWire.decode(p)?.samples, [100, 89, 99])
            playback = p
        }
        XCTAssertNil(HUDVoiceWire.playback([], id: 1, sequence: 0))
        XCTAssertNil(HUDVoiceWire.playback(Array(repeating: 0, count: 321), id: 1, sequence: 0))

        var carriedIndex = 0
        var carriedError = 0.0
        var resetError = 0.0
        for block in 0..<10 {
            let source = (0..<320).map { Int16(12000 * sin(Double(block * 320 + $0) * 2 * Double.pi * 440 / 8000)) }
            var continuous = HUDVoiceWire.playback(source, id: 1, sequence: block, index: &carriedIndex)!
            var reset = HUDVoiceWire.playback(source, id: 1, sequence: block)!
            continuous[0] = 0xA1
            reset[0] = 0xA1
            let good = HUDVoiceWire.decode(continuous)!.samples
            let bad = HUDVoiceWire.decode(reset)!.samples
            for i in source.indices {
                carriedError += pow(Double(source[i]) - Double(good[i]), 2)
                resetError += pow(Double(source[i]) - Double(bad[i]), 2)
            }
        }
        XCTAssertLessThan(carriedError, resetError)
    }

    func testAINavigationIntentsAndContextExpiry() throws {
        let navContext = "15BD271D-2170-4CE8-99C2-AB83C8B0BD87"
        if case .navigation(.select(let index, let context)) = try HUDAssistantPlan.parse("{\"action\":\"navigation_select\",\"value\":1,\"context\":\"\(navContext)\"}") {
            XCTAssertEqual(index, 0)
            XCTAssertEqual(context, navContext)
        } else {
            XCTFail("Missing selection intent")
        }

        if case .navigation(.start(let context)) = try HUDAssistantPlan.parse("{\"action\":\"navigation_start\",\"context\":\"\(navContext)\"}") {
            XCTAssertEqual(context, navContext)
        } else {
            XCTFail("Missing start intent")
        }

        let invalidNav = [
            "{\"action\":\"navigation_select\",\"value\":0,\"context\":\"\(navContext)\"}",
            "{\"action\":\"navigation_select\",\"value\":6,\"context\":\"\(navContext)\"}",
            "{\"action\":\"navigation_select\",\"value\":true,\"context\":\"\(navContext)\"}",
            "{\"action\":\"navigation_select\",\"value\":1.5,\"context\":\"\(navContext)\"}",
            "{\"action\":\"navigation_select\",\"value\":1}",
            "{\"action\":\"navigation_start\",\"context\":\"made-up\"}",
            "{\"action\":\"navigation_start\",\"context\":\"\(navContext)\",\"value\":1}"
        ]
        for invalid in invalidNav {
            XCTAssertThrowsError(try HUDAssistantPlan.parse(invalid))
        }

        let chooseFirst = HUDNavigationIntent.select(index: 0, context: navContext)
        let beginTrip = HUDNavigationIntent.start(context: navContext)
        func permits(
            _ intent: HUDNavigationIntent,
            context: String = navContext,
            age: Double = 10,
            session: Bool = true,
            count: Int = 3,
            searching: Bool = false,
            preview: Bool = false
        ) -> Bool {
            intent.isAllowed(currentContext: context, age: age, hasSession: session, resultsCount: count, searching: searching, previewReady: preview)
        }

        XCTAssertTrue(permits(chooseFirst))
        XCTAssertFalse(permits(chooseFirst, count: 0))
        XCTAssertFalse(permits(chooseFirst, context: UUID().uuidString))
        XCTAssertFalse(permits(chooseFirst, age: 300))
        XCTAssertFalse(permits(chooseFirst, age: -1))
        XCTAssertFalse(permits(chooseFirst, session: false))
        XCTAssertFalse(permits(chooseFirst, searching: true))
        XCTAssertFalse(permits(beginTrip))
        XCTAssertTrue(permits(beginTrip, preview: true))
        XCTAssertFalse(permits(beginTrip, context: UUID().uuidString, preview: true))
        XCTAssertFalse(permits(beginTrip, session: false, preview: true))
        XCTAssertFalse(permits(beginTrip, age: 301, preview: true))
        XCTAssertFalse(permits(beginTrip, searching: true, preview: true))
        XCTAssertFalse(permits(.select(index: 3, context: navContext), count: 3))
    }

    func testHistoryRequests() {
        let historySelection = HUDHistoryRequest(Data([0x55, 1, 2, 0, 0, 0, 0x78, 0x56, 0x34, 0x12, 4]))
        XCTAssertEqual(historySelection?.session, 2)
        XCTAssertEqual(historySelection?.token, 0x12345678)
        XCTAssertEqual(historySelection?.index, 4)
        XCTAssertEqual(HUDHistoryRequest(Data([0x55, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]))?.action, 0)

        let invalid = [
            Data([0x55, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0]),
            Data([0x55, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0]),
            Data([0x55, 1, 1, 0, 0, 0, 1, 0, 0, 0, 5]),
            Data([0x55, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0]),
            Data([0x55, 2, 1, 0, 0, 0, 1, 0, 0, 0, 0]),
            Data([0x55, 1])
        ]
        for packet in invalid {
            XCTAssertNil(HUDHistoryRequest(packet))
        }
    }

    func testSafetyPacketEncoding() {
        let packet = HUDWire.safety(
            limitKmh: 60,
            cameraMetres: 250,
            overspeed: true,
            cameraWarning: true,
            limitIsOSM: true,
            alertTone: 3,
            alertSeq: 9
        )
        XCTAssertEqual(packet, Data([5, 60, 0xFA, 0x00, 0x07, 3, 9, 0]))

        let cleared = HUDWire.safety(
            limitKmh: 0,
            cameraMetres: nil,
            overspeed: false,
            cameraWarning: false,
            limitIsOSM: false,
            alertTone: 0,
            alertSeq: 0
        )
        XCTAssertEqual(cleared, Data([5, 0, 0xFF, 0xFF, 0, 0, 0, 0]))

        let clamped = HUDWire.safety(
            limitKmh: 400,
            cameraMetres: 5000,
            overspeed: false,
            cameraWarning: false,
            limitIsOSM: false,
            alertTone: 9,
            alertSeq: 1
        )
        XCTAssertEqual(clamped, Data([5, 250, 0xD0, 0x07, 0, 0, 1, 0]))

        let extended = HUDWire.safety(
            limitKmh: 50,
            cameraMetres: 300,
            overspeed: false,
            cameraWarning: true,
            limitIsOSM: false,
            alertTone: 0,
            alertSeq: 2,
            limitIsEstimated: true,
            hazardKind: VNHazardKind.railway.rawValue
        )
        XCTAssertEqual(extended, Data([5, 50, 0x2C, 0x01, 0x0A, 0, 2, 3]))

        let clampedKind = HUDWire.safety(
            limitKmh: 60,
            cameraMetres: nil,
            overspeed: false,
            cameraWarning: false,
            limitIsOSM: false,
            alertTone: 0,
            alertSeq: 0,
            limitIsEstimated: false,
            hazardKind: 9
        )
        XCTAssertEqual(clampedKind, Data([5, 60, 0xFF, 0xFF, 0, 0, 0, 0]))
    }

    func testVietnamTravelLaw() {
        // Motorcycle (>50cc) per Circular 38/2024/TT-BGTVT
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .motorcycle, roadClass: .primary, isDualOrMultiLaneOneWay: true, inPopulatedArea: true, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 60)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .motorcycle, roadClass: .secondary, isDualOrMultiLaneOneWay: false, inPopulatedArea: true, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 50)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .motorcycle, roadClass: .trunk, isDualOrMultiLaneOneWay: true, inPopulatedArea: false, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 70)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .motorcycle, roadClass: .primary, isDualOrMultiLaneOneWay: false, inPopulatedArea: false, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 60)
        let explicitMoto = VNTravelLaw.resolveLimit(vehicle: .motorcycle, roadClass: .primary, isDualOrMultiLaneOneWay: true, inPopulatedArea: false, explicitMaxspeed: 80, explicitMotoMaxspeed: 60, lawEnabled: true, manualLimit: 50)
        XCTAssertEqual(explicitMoto.limitKmh, 60)
        XCTAssertEqual(explicitMoto.source, .explicitSign)

        // Moped (<50cc / electric bike) ceiling 40 km/h
        let mopedDefault = VNTravelLaw.resolveLimit(vehicle: .moped, roadClass: .trunk, isDualOrMultiLaneOneWay: true, inPopulatedArea: false, explicitMaxspeed: 80, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 60)
        XCTAssertEqual(mopedDefault.limitKmh, 40)
        XCTAssertEqual(mopedDefault.source, .vietnamLaw)
        let mopedSignedLow = VNTravelLaw.resolveLimit(vehicle: .moped, roadClass: .livingStreet, isDualOrMultiLaneOneWay: false, inPopulatedArea: true, explicitMaxspeed: 30, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 60)
        XCTAssertEqual(mopedSignedLow.limitKmh, 30)
        XCTAssertEqual(mopedSignedLow.source, .explicitSign)

        // Car
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .car, roadClass: .motorway, isDualOrMultiLaneOneWay: true, inPopulatedArea: false, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 100)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .car, roadClass: .trunk, isDualOrMultiLaneOneWay: true, inPopulatedArea: false, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 90)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .car, roadClass: .primary, isDualOrMultiLaneOneWay: false, inPopulatedArea: false, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 80)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .car, roadClass: .primary, isDualOrMultiLaneOneWay: true, inPopulatedArea: true, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 60)
        XCTAssertEqual(VNTravelLaw.resolveLimit(vehicle: .car, roadClass: .secondary, isDualOrMultiLaneOneWay: false, inPopulatedArea: true, explicitMaxspeed: 0, explicitMotoMaxspeed: 0, lawEnabled: true, manualLimit: 0).limitKmh, 50)
    }

    func testVNSafetyIndexRoundTripAndLookup() {
        let baseLat = 21.0285
        let baseLon = 105.8542
        let data = VNSafetyIndex.encode(
            hazards: [
                .init(lat: baseLat + 0.0020, lon: baseLon, kind: .railway, maxspeedKmh: 0), // ~222 m North
                .init(lat: baseLat - 0.0010, lon: baseLon, kind: .speedCamera, maxspeedKmh: 50) // behind when going North
            ],
            urbanZones: [
                .init(lat: baseLat, lon: baseLon, radiusMetres: 5000)
            ],
            ways: [
                (maxspeedKmh: 0, motoMaxspeedKmh: 0, flags: 0x03 | 0x08, points: [(baseLat - 0.005, baseLon), (baseLat + 0.005, baseLon)]), // primary dual carriageway, urban inferred
                (maxspeedKmh: 50, motoMaxspeedKmh: 0, flags: 0x03, points: [(baseLat + 0.01, baseLon), (baseLat + 0.02, baseLon)]) // explicit 50
            ]
        )
        guard let index = VNSafetyIndex(data: data) else {
            return XCTFail("Failed to decode HUDS binary")
        }
        XCTAssertEqual(index.hazardCount, 2)
        XCTAssertEqual(index.urbanCount, 1)
        XCTAssertEqual(index.wayCount, 2)

        // Going North on dual primary inside urban zone -> 60 km/h (law) + railway ~222 m ahead (ignores camera behind)
        let eval1 = index.evaluate(latitude: baseLat, longitude: baseLon, course: 0, speedMps: 10, vehicle: .motorcycle, lawEnabled: true, manualLimit: 40, customHazards: [])
        XCTAssertEqual(eval1.limitKmh, 60)
        XCTAssertEqual(eval1.limitSource, .vietnamLaw)
        XCTAssertEqual(eval1.hazardKind, .railway)
        XCTAssertNotNil(eval1.hazardMetres)
        if let m = eval1.hazardMetres { XCTAssertTrue((210...235).contains(m)) }

        // Custom hazard with speedLimitKmh overrides within 60 m
        let custom = VNCustomHazard(latitude: baseLat + 0.0002, longitude: baseLon, kind: .schoolZone, speedLimitKmh: 40, name: "Trường TH")
        let eval2 = index.evaluate(latitude: baseLat, longitude: baseLon, course: 0, speedMps: 8, vehicle: .motorcycle, lawEnabled: true, manualLimit: 60, customHazards: [custom])
        XCTAssertEqual(eval2.limitKmh, 40)
        XCTAssertEqual(eval2.limitSource, .explicitSign)
        XCTAssertEqual(eval2.hazardKind, .schoolZone)

        // Explicit maxspeed segment
        let eval3 = index.evaluate(latitude: baseLat + 0.015, longitude: baseLon, course: 0, speedMps: 10, vehicle: .motorcycle, lawEnabled: true, manualLimit: 60, customHazards: [])
        XCTAssertEqual(eval3.limitKmh, 50)
        XCTAssertEqual(eval3.limitSource, .explicitSign)

        // Bad magic rejected
        XCTAssertNil(VNSafetyIndex(data: Data("BAD!".utf8)))
    }

    func testVNCustomHazardParsersAndMerge() {
        let gpx = """
        <?xml version="1.0"?>
        <gpx version="1.1">
          <wpt lat="21.0285" lon="105.8542"><name>Camera phạt nguội 60</name></wpt>
          <wpt lat="21.0300" lon="105.8550"><name>Đường sắt giao cắt</name></wpt>
        </gpx>
        """
        let fromGPX = VNCustomHazardParser.parse(data: Data(gpx.utf8), fileExtension: "gpx")
        XCTAssertEqual(fromGPX.count, 2)
        XCTAssertEqual(fromGPX[0].kind, .speedCamera)
        XCTAssertEqual(fromGPX[0].speedLimitKmh, 60)
        XCTAssertEqual(fromGPX[1].kind, .railway)

        let geojson = """
        {"type":"FeatureCollection","features":[
          {"type":"Feature","geometry":{"type":"Point","coordinates":[106.7,10.77]},"properties":{"name":"Camera đèn đỏ ngã tư","type":"red_light"}},
          {"type":"Feature","geometry":{"type":"Point","coordinates":[106.71,10.78]},"properties":{"name":"Trạm thu phí","type":"toll"}}
        ]}
        """
        let fromGeo = VNCustomHazardParser.parse(data: Data(geojson.utf8), fileExtension: "geojson")
        XCTAssertEqual(fromGeo.count, 2)
        XCTAssertEqual(fromGeo[0].kind, .redLightCamera)
        XCTAssertEqual(fromGeo[1].kind, .tollBooth)

        let csv = """
        lat,lon,type,limit,name
        21.0285,105.8542,camera,50,Cam Giải Phóng
        21.0350,105.8600,school,40,Trường tiểu học
        """
        let fromCSV = VNCustomHazardParser.parse(data: Data(csv.utf8), fileExtension: "csv")
        XCTAssertEqual(fromCSV.count, 2)
        XCTAssertEqual(fromCSV[0].kind, .speedCamera)
        XCTAssertEqual(fromCSV[0].speedLimitKmh, 50)
        XCTAssertEqual(fromCSV[1].kind, .schoolZone)

        // Merge deduplicates same kind within 25 m
        let merged = VNCustomHazardParser.merge(existing: [fromGPX[0]], incoming: fromCSV)
        XCTAssertEqual(merged.added, 1)
        XCTAssertEqual(merged.merged.count, 2)
    }

    func testVNSafetyIndexVisibleAnnotations() {
        let baseLat = 21.0285
        let baseLon = 105.8542
        let data = VNSafetyIndex.encode(
            hazards: [
                .init(lat: baseLat + 0.001, lon: baseLon + 0.001, kind: .speedCamera, maxspeedKmh: 60),
                .init(lat: baseLat + 0.00105, lon: baseLon + 0.00105, kind: .speedCamera, maxspeedKmh: 60), // thinned same kind
                .init(lat: baseLat + 0.002, lon: baseLon + 0.002, kind: .railway, maxspeedKmh: 0),
                .init(lat: baseLat + 0.5, lon: baseLon + 0.5, kind: .tollBooth, maxspeedKmh: 0) // outside viewport
            ],
            urbanZones: [],
            ways: [
                (maxspeedKmh: 50, motoMaxspeedKmh: 0, flags: 0x03, points: [(baseLat, baseLon), (baseLat + 0.0005, baseLon)]),
                (maxspeedKmh: 60, motoMaxspeedKmh: 50, flags: 0x03, points: [(baseLat + 0.0006, baseLon), (baseLat + 0.0009, baseLon)]), // same thinning bucket as above
                (maxspeedKmh: 70, motoMaxspeedKmh: 0, flags: 0x03, points: [(baseLat + 0.008, baseLon), (baseLat + 0.009, baseLon)]) // distinct bucket
            ]
        )
        guard let index = VNSafetyIndex(data: data) else {
            return XCTFail("Failed to decode HUDS binary")
        }
        let customIn = VNCustomHazard(latitude: baseLat + 0.0003, longitude: baseLon + 0.0003, kind: .schoolZone, speedLimitKmh: 40, name: "Trường A")
        let customOut = VNCustomHazard(latitude: baseLat + 0.6, longitude: baseLon + 0.6, kind: .danger, speedLimitKmh: nil, name: "Xa")

        let visible = index.visibleAnnotations(
            minLat: baseLat - 0.02, maxLat: baseLat + 0.02,
            minLon: baseLon - 0.02, maxLon: baseLon + 0.02,
            vehicle: .motorcycle,
            customHazards: [customIn, customOut]
        )
        XCTAssertTrue(visible.hazards.contains(where: { $0.isCustom && $0.kind == .schoolZone }))
        XCTAssertFalse(visible.hazards.contains(where: { $0.name == "Xa" }))
        XCTAssertEqual(visible.hazards.filter { !$0.isCustom && $0.kind == .speedCamera }.count, 1)
        XCTAssertEqual(visible.hazards.filter { !$0.isCustom && $0.kind == .railway }.count, 1)
        XCTAssertFalse(visible.hazards.contains(where: { $0.kind == .tollBooth }))
        XCTAssertEqual(visible.speedBadges.count, 2)
    }

    func testQuickPOIRequest() {
        let fuel = HUDQuickPOIRequest(Data([0x57, 0x01, 0x00, 0x00, 0x00, 0]))
        XCTAssertEqual(fuel?.session, 1)
        XCTAssertEqual(fuel?.index, 0)
        XCTAssertEqual(fuel?.query, "trạm xăng")

        let ev = HUDQuickPOIRequest(Data([0x57, 0x78, 0x56, 0x34, 0x12, 1]))
        XCTAssertEqual(ev?.session, 0x12345678)
        XCTAssertEqual(ev?.query, "trạm sạc xe điện")

        let cafe = HUDQuickPOIRequest(Data([0x57, 2, 0, 0, 0, 2]))
        XCTAssertEqual(cafe?.query, "quán cà phê")

        XCTAssertNil(HUDQuickPOIRequest(Data([0x57, 0, 0, 0, 0, 0]))) // zero session
        XCTAssertNil(HUDQuickPOIRequest(Data([0x57, 1, 0, 0, 0, 3]))) // out of range index
        XCTAssertNil(HUDQuickPOIRequest(Data([0x57, 1, 0, 0, 0])))    // wrong length
        XCTAssertNil(HUDQuickPOIRequest(Data([0x56, 1, 0, 0, 0, 0]))) // wrong opcode
    }

    func testTurnCueTracker() {
        var tracker = HUDTurnCueTracker()
        XCTAssertNil(tracker.update(stepEnd: 500, distanceToTurn: 300, maneuver: 2))
        XCTAssertEqual(tracker.update(stepEnd: 500, distanceToTurn: 200, maneuver: 2), .approach200m)
        XCTAssertNil(tracker.update(stepEnd: 500, distanceToTurn: 180, maneuver: 2)) // deduped
        XCTAssertEqual(tracker.update(stepEnd: 500, distanceToTurn: 50, maneuver: 2), .imminent50m)
        XCTAssertNil(tracker.update(stepEnd: 500, distanceToTurn: 30, maneuver: 2))  // deduped
        // New step resets stage
        XCTAssertEqual(tracker.update(stepEnd: 900, distanceToTurn: 210, maneuver: 1), .approach200m)
        // Straight maneuver emits nothing
        XCTAssertNil(tracker.update(stepEnd: 1200, distanceToTurn: 180, maneuver: 0))
        // Arrival
        XCTAssertEqual(tracker.update(stepEnd: 1500, distanceToTurn: 25, maneuver: 6), .arrived)
        XCTAssertNil(tracker.update(stepEnd: 1500, distanceToTurn: 10, maneuver: 6))
        tracker.reset()
        XCTAssertEqual(tracker.update(stepEnd: 1500, distanceToTurn: 20, maneuver: 6), .arrived)
    }

    func testYouTubeWebSearchParser() {
        let req = HUDYouTubeSearch.webSearchRequest("sơn tùng mtp")
        XCTAssertNotNil(req)
        XCTAssertTrue(req?.url?.absoluteString.contains("youtube.com/results") == true)
        XCTAssertNil(HUDYouTubeSearch.webSearchRequest("   "))

        let html = """
        <html><script>var ytInitialData = {"contents":{"items":[
          {"videoRenderer":{"videoId":"0p316siFeYY","title":{"runs":[{"text":"Bài 1 &amp; Remix"}]}}},
          {"videoRenderer":{"videoId":"0p316siFeYY","title":{"runs":[{"text":"Duplicate"}]}}},
          {"videoRenderer":{"videoId":"fXvYHPByWLw","title":{"simpleText":"Bài 2 &#39;Live&#39;"}}},
          {"videoRenderer":{"videoId":"bad","title":{"simpleText":"Ignored"}}}
        ]}};</script></html>
        """
        let parsed = HUDYouTubeSearch.parseWebSearch(Data(html.utf8), limit: 5)
        XCTAssertEqual(parsed?.count, 2)
        XCTAssertEqual(parsed?[0].title, "Bài 1 & Remix")
        XCTAssertEqual(parsed?[0].url.absoluteString, "https://www.youtube.com/watch?v=0p316siFeYY")
        XCTAssertEqual(parsed?[1].title, "Bài 2 'Live'")
        XCTAssertEqual(parsed?[1].url.absoluteString, "https://www.youtube.com/watch?v=fXvYHPByWLw")
        XCTAssertNil(HUDYouTubeSearch.parseWebSearch(Data("<html>no data</html>".utf8)))
    }
}
