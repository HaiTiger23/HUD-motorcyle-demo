import Foundation
import MapKit
import CoreLocation
import UIKit

extension NavigationModel {
    func mapApplicationStateChanged() {
        cancelMapRequest()
        snapshotAttemptAt = .distantPast
        if navigating { renderIfNeeded() }
        else if let latest { warmMapSnapshotIfNeeded(from: latest) }
    }

    func renderIfNeeded() {
        guard navigating, bluetooth.ready, !bluetooth.cameraActive, !bluetooth.voiceActive, !bluetooth.speakerActive, !planning,
              externalGuidance || route != nil else { return }
        let now = Date()
        let fix = simulating ? simulationFix : latest.flatMap { abs($0.timestamp.timeIntervalSince(now)) < 10 ? $0 : nil }
        let predicted = simulating ? fix : fix.map { predictedLocation($0, now: now) }
        // Browsing a fixed location does not depend on GPS continuing to report.
        guard let center = browseCenter ?? predicted?.coordinate else { return }
        let light = mapUsesLightStyle()
        if let fix {
            renderedMarker = markerState.update(speed: fix.speed, horizontalAccuracy: fix.horizontalAccuracy,
                course: fix.course, courseAccuracy: fix.courseAccuracy,
                age: fix.timestamp.timeIntervalSince(now), now: now)
        }
        let heading = browseCenter != nil ? browseHeading :
            fix.map { $0.course >= 0 && $0.speed > 1.5 ? $0.course : lastViewHeading } ?? lastViewHeading
        if browseCenter == nil { lastViewHeading = heading }

        let appState = UIApplication.shared.applicationState
        let inBackground = appState == .background
        // Restore the Apple image when browsing back into its coverage. Keep the last one
        // even after a background tile request replaces the current base.
        let maxAppleZoom = 2.25
        if inBackground, cachedBase?.isRaster == true, let apple = lastAppleBase {
            let zoom = apple.distance / cameraDistance
            if zoom <= maxAppleZoom,
               Self.roomInBase(apple, center: center, heading: heading, scale: zoom) >= 12 {
                cancelMapRequest()
                cachedBase = apple
                rebuildCachedRoutePath()
                forceFrame = true
                HUDDiagnostics.record("HUD map: restored Apple base in background")
            }
        }

        // Keep composing from the current base while a replacement loads.
        let base = cachedBase
        let scale = base.map { $0.distance / cameraDistance } ?? 1
        let room = base.map { Self.roomInBase($0, center: center, heading: heading, scale: scale) } ?? -.infinity
        let moving = browseCenter == nil && (fix?.speed ?? 0) >= 1
        let needsBase: Bool
        if inBackground, let base, !base.isRaster {
            // Start refreshing before the moving rider reaches the edge. Panning and modest
            // zoom can reuse the existing Apple projection until the requested view leaves it.
            let verticalMargin = (base.image.size.height - Double(HUDWire.imageHeight) / scale) / 2
            let refreshMargin = min(80, max(0, verticalMargin * 0.7))
            needsBase = room < (moving ? refreshMargin : 0) || scale > maxAppleZoom
        } else {
            needsBase = base == nil || base?.isRaster != inBackground || base?.light != light ||
                abs(scale - 1) > 0.001 || room < 40
        }
        if rendering && now.timeIntervalSince(snapshotAttemptAt) > 18 {
            cancelMapRequest()
            snapshotAttemptAt = now
        }
        if needsBase, !rendering, appState != .inactive, now.timeIntervalSince(snapshotAttemptAt) >= 2 {
            requestMapBase(center: center, heading: heading, light: light, inBackground: inBackground)
        }

        let changed = sentBaseVersion != baseVersion || sentInstruction != instruction || sentMarker != renderedMarker
        let wantFrame = forceFrame || sentCameraEpoch != cameraEpoch || (moving
            ? now.timeIntervalSince(lastRender) >= 0.1
            : HUDMapCadence.sendFrame(age: now.timeIntervalSince(lastRender),
                movement: fix.flatMap { current in sentLocation.map { current.distance(from: $0) } } ?? 0,
                changed: changed, speed: 0))
        guard let base, room >= 0, !bluetooth.busy, !encoding, wantFrame else { return }
        var motion: MapFrameMotion?
        let availableMargin = min(Double(HUDWire.maxMotionMargin), room * scale)
        if moving, !externalGuidance, !base.isRaster, let fix, fix.speed >= 2, fix.course >= 0,
           fix.courseAccuracy >= 0, fix.courseAccuracy <= 25, fix.horizontalAccuracy <= 25,
           abs(fix.timestamp.timeIntervalSince(now)) < 2, availableMargin >= Double(HUDWire.minMotionMargin) {
            let speed = fix.speed * (simulating ? Double(simulationRate) : 1)
            let ahead = Self.ahead(of: center, heading: heading, metres: speed)
            let a = base.point(for: center), b = base.point(for: ahead)
            let pixels = hypot(b.x - a.x, b.y - a.y) * scale
            if pixels.isFinite && pixels >= 1 {
                // Budget for the in-flight JPEG and the wait for the following one.
                let wantedMargin = max(24, ceil(pixels * 0.9 / 8) * 8)
                var previousFrame: UInt32 = 0
                var advance: Int16 = 0
                if let previous = frameContexts.last, previous.hasMotion, sentBaseVersion == baseVersion,
                   sentCameraEpoch == cameraEpoch, abs(previous.scale - scale) < 0.001 {
                    let turn = (heading - previous.heading + 540).truncatingRemainder(dividingBy: 360) - 180
                    let point = base.point(for: previous.center)
                    let angle = (heading - base.heading) * .pi / 180
                    let dy = ((point.y - a.y) * cos(angle) - (point.x - a.x) * sin(angle)) * scale
                    if abs(turn) <= 5, abs(dy) <= Double(HUDWire.maxMotionMargin) * 2 {
                        previousFrame = previous.id
                        advance = Int16(dy.rounded())
                    }
                }
                motion = MapFrameMotion(speed: UInt16(min(2000, (pixels * 10).rounded())),
                    marker: renderedMarker, light: base.light, margin: UInt8(min(availableMargin, wantedMargin)),
                    previousFrame: previousFrame, advance: advance)
            }
        }
        let job = MapRenderJob(base: base, location: predicted, marker: renderedMarker, viewHeading: heading,
            scale: scale, center: center, motion: motion, epoch: cameraEpoch, baseVersion: baseVersion, routePath: cachedRoutePath,
            instruction: instruction, externalGuidance: externalGuidance, revision: revision)
        encoding = true
        lastRender = now
        Task.detached(priority: .userInitiated) { [weak self] in
            let result = Self.renderFrame(job)
            await self?.finishRender(job, result: result)
        }
    }

    nonisolated static func roomInBase(_ base: HUDMapBase, center: CLLocationCoordinate2D,
                                              heading: Double, scale: Double) -> Double {
        let point = base.point(for: center)
        let radians = (heading - base.heading) * .pi / 180
        let cosine = abs(cos(radians)), sine = abs(sin(radians))
        let width = Double(HUDWire.imageWidth) / (2 * scale)
        let height = Double(HUDWire.imageHeight) / (2 * scale)
        let roomX = min(point.x, base.image.size.width - point.x) - (width * cosine + height * sine)
        let roomY = min(point.y, base.image.size.height - point.y) - (width * sine + height * cosine)
        return min(roomX, roomY)
    }

    func finishRender(_ job: MapRenderJob, result: (image: UIImage, jpeg: Data)?) {
        encoding = false
        guard let result, navigating, job.revision == revision, job.epoch == cameraEpoch,
              job.baseVersion == baseVersion else { return }
        // A JPEG can fill the BLE write queue. Give pending turn information a slot first.
        sendRideInfo()
        guard let id = bluetooth.send(jpeg: result.jpeg, externalGuidance: job.externalGuidance, motion: job.motion) else { return }
        preview = result.image
        forceFrame = false
        sentLocation = job.location
        sentInstruction = job.instruction
        sentBaseVersion = job.baseVersion
        sentCameraEpoch = job.epoch
        sentMarker = job.marker
        if !loggedFirstFrame {
            loggedFirstFrame = true
            HUDDiagnostics.record("HUD map: first frame; raster=\(job.base.isRaster); appState=\(UIApplication.shared.applicationState.rawValue)")
        }
        frameContexts.append(FrameContext(id: id, base: job.base, center: job.center, heading: job.viewHeading,
            scale: job.scale, hasMotion: job.motion != nil))
        if frameContexts.count > 24 { frameContexts.removeFirst(frameContexts.count - 24) }
    }

    func resetMapRenderer() {
        cancelMapRequest()
        cachedRoutePath = nil
        snapshotAttemptAt = .distantPast
        baseVersion &+= 1
        sentBaseVersion = -1
        sentLocation = nil
        sentInstruction = ""
        lastRender = .distantPast
        sentCameraEpoch = -1
    }

    func warmMapSnapshotIfNeeded(from location: CLLocation) {
        guard UIApplication.shared.applicationState == .active, bluetooth.ready,
              !navigating, !preparing, !rendering, Date().timeIntervalSince(snapshotAttemptAt) >= 3 else { return }
        let light = mapUsesLightStyle()
        let stale = Date().timeIntervalSince(snapshotAt) > 180
        let moved = snapshotLocation.map { location.distance(from: $0) > 150 } ?? true
        guard cachedBase == nil || cachedBase?.isRaster == true || cachedBase?.light != light || stale || moved else { return }
        requestMapBase(center: location.coordinate, heading: 0, light: light, inBackground: false)
    }
    func rebuildCachedRoutePath() {
        guard let base = cachedBase else { return }
        let path = CGMutablePath()
        if let route, !externalGuidance {
            for index in 0..<route.polyline.pointCount {
                let point = base.point(for: route.polyline.points()[index].coordinate)
                if index == 0 { path.move(to: point) } else { path.addLine(to: point) }
            }
        }
        cachedRoutePath = path
        baseVersion &+= 1
    }
    func resetCamera() {
        cameraDistance = 800; browseCenter = nil; browseHeading = 0
        cameraEpoch &+= 1; frameContexts = []
    }
    func handleMapControl(_ control: HUDMapControl) {
        if control.command == .stop {
            stop()
            HUDDiagnostics.record("HUD map: trip stopped from HUD")
            return
        }
        guard navigating else { return }
        let frame = frameContexts.last { $0.id == control.frameID }
        switch control.command {
        case .zoomIn: cameraDistance = max(180, cameraDistance / 1.5)
        case .zoomOut: cameraDistance = min(5000, cameraDistance * 1.5)
        case .follow: browseCenter = nil
        case .transform:
            cameraDistance = min(5000, max(180, cameraDistance / (Double(control.dx) / 100)))
            if abs(control.dy) >= 4, let frame {
                if browseCenter == nil { browseCenter = frame.center; browseHeading = frame.heading }
                browseHeading = (browseHeading - Double(control.dy) + 360).truncatingRemainder(dividingBy: 360)
            }
        case .browse:
            guard let frame else { return }
            browseCenter = frame.center
            browseHeading = frame.heading
        case .pan:
            guard let frame else { return }
            let origin = MKMapPoint(frame.center)
            let point = frame.base.point(for: frame.center)
            let x = frame.base.point(for: MKMapPoint(x: origin.x + 1000, y: origin.y).coordinate)
            let y = frame.base.point(for: MKMapPoint(x: origin.x, y: origin.y + 1000).coordinate)
            // Invert the same rotation and zoom used to draw the frame.
            let radians = (frame.heading - frame.base.heading) * .pi / 180
            let dx = (Double(control.dx) * cos(radians) - Double(control.dy) * sin(radians)) / frame.scale
            let dy = (Double(control.dx) * sin(radians) + Double(control.dy) * cos(radians)) / frame.scale
            guard let offset = HUDMapControl.mapOffset(dx: dx, dy: dy,
                axisX: (x.x - point.x, x.y - point.y), axisY: (y.x - point.x, y.y - point.y)) else { return }
            let world = MKMapSize.world.width
            let shiftedX = origin.x + offset.x * 1000
            browseCenter = MKMapPoint(x: (shiftedX.truncatingRemainder(dividingBy: world) + world)
                .truncatingRemainder(dividingBy: world), y: max(0, min(world, origin.y + offset.y * 1000))).coordinate
            browseHeading = frame.heading
        case .stop: return
        }
        cameraEpoch &+= 1
        forceFrame = true
        cancelMapRequest()
        snapshotAttemptAt = .distantPast
        HUDDiagnostics.record("HUD map: control=\(control.command.rawValue); appState=\(UIApplication.shared.applicationState.rawValue)")
        renderIfNeeded()
    }

    func requestMapBase(center: CLLocationCoordinate2D, heading: Double, light: Bool, inBackground: Bool) {
        let request = UUID()
        mapRequest = request
        rendering = true
        snapshotAttemptAt = Date()
        let distance = cameraDistance
        if inBackground {
            mapSnapshotBackgroundTask = UIApplication.shared.beginBackgroundTask(withName: "HUD map refresh") { [weak self] in
                guard let self, self.mapRequest == request else { return }
                self.cancelMapRequest()
                self.snapshotAttemptAt = Date()
            }
            // MapKit can deliver while backgrounded on the tested device. Give it time to
            // produce an Apple image, then let the street tiles cover a slow or failed request.
            tileTask = Task { [weak self] in
                do { try await Task.sleep(for: .seconds(8)) }
                catch { return }
                self?.startStreetTileFallback(request: request, center: center, distance: distance, light: light)
            }
            HUDDiagnostics.record("HUD map: requested Apple base in background")
        }
        let options = MKMapSnapshotter.Options()
        // Use the compact capture from the original app for background requests.
        options.size = inBackground ? CGSize(width: 300, height: 200)
            : CGSize(width: HUDWire.imageWidth + 448, height: HUDWire.imageHeight + 448)
        options.scale = 1
        options.traitCollection = UITraitCollection(userInterfaceStyle: light ? .light : .dark)
        options.mapType = .standard
        options.showsBuildings = false
        options.pointOfInterestFilter = .excludingAll
        let captureDistance = inBackground ? distance : distance * options.size.height / Double(HUDWire.imageHeight + 240)
        // Enlarge the compact image before cropping so it still has room for panning.
        let baseDistance = inBackground ? distance * 1.6 : distance
        options.camera = MKMapCamera(lookingAtCenter: center, fromDistance: captureDistance, pitch: 0, heading: heading)
        let operation = MKMapSnapshotter(options: options)
        snapshotter = operation
        operation.start { [weak self, weak operation] snapshot, error in
            guard let self, let operation, self.mapRequest == request, self.snapshotter === operation else { return }
            if let snapshot {
                self.tileTask?.cancel()
                if inBackground {
                    let elapsed = Int(Date().timeIntervalSince(self.snapshotAttemptAt) * 1000)
                    HUDDiagnostics.record("HUD map: Apple base completed; ms=\(elapsed); appState=\(UIApplication.shared.applicationState.rawValue)")
                }
                let base = HUDMapBase(image: snapshot.image, projection: .apple(snapshot),
                    distance: baseDistance, heading: heading, light: light)
                self.completeMapRequest(request, center: center, base: base, error: nil)
            } else if inBackground {
                self.startStreetTileFallback(request: request, center: center, distance: distance, light: light)
            } else {
                self.completeMapRequest(request, center: center, base: nil, error: error)
            }
        }
    }

    func startStreetTileFallback(request: UUID, center: CLLocationCoordinate2D, distance: Double, light: Bool) {
        guard mapRequest == request else { return }
        let operation = snapshotter
        snapshotter = nil
        operation?.cancel()
        tileTask?.cancel()
        let size = CGSize(width: HUDWire.imageWidth + 240, height: HUDWire.imageHeight + 240)
        HUDDiagnostics.record("HUD map: Apple base unavailable, loading street tiles")
        tileTask = Task { [weak self] in
            do {
                let base = try await HUDBackgroundMap.shared.load(center: center, distance: distance, size: size, light: light)
                self?.completeMapRequest(request, center: center, base: base, error: nil)
            } catch {
                self?.completeMapRequest(request, center: center, base: nil, error: error)
            }
        }
    }

    func completeMapRequest(_ request: UUID, center: CLLocationCoordinate2D,
                                    base: HUDMapBase?, error: Error?) {
        guard request == mapRequest else { return }
        mapRequest = nil
        snapshotter = nil
        tileTask = nil
        rendering = false
        snapshotAttemptAt = Date()
        defer { endMapSnapshotBackground() }
        guard let base else {
            let error = error as NSError?
            HUDDiagnostics.record("HUD map: tiles failed; domain=\(error?.domain ?? "none"); code=\(error?.code ?? -1); appState=\(UIApplication.shared.applicationState.rawValue)")
            return
        }
        cachedBase = base
        if !base.isRaster { lastAppleBase = base }
        snapshotLocation = CLLocation(latitude: center.latitude, longitude: center.longitude)
        snapshotAt = Date()
        rebuildCachedRoutePath()
        HUDDiagnostics.record("HUD map: street base ready; raster=\(base.isRaster); appState=\(UIApplication.shared.applicationState.rawValue)")
        renderIfNeeded()
    }
    /// Set by HUD map controls: send a frame on the next tick even when nothing moved.

    /// iPhone GPS updates about once a second; between fixes, advance the bike along its
    /// course at its speed (up to 1.5 s) so every frame shows fresh motion.
    func predictedLocation(_ fix: CLLocation, now: Date) -> CLLocation {
        guard browseCenter == nil, fix.speed >= 1, fix.course >= 0 else { return fix }
        let dt = min(1.5, max(0, now.timeIntervalSince(fix.timestamp)))
        let c = Self.ahead(of: fix.coordinate, heading: fix.course, metres: fix.speed * dt)
        return CLLocation(coordinate: c, altitude: fix.altitude, horizontalAccuracy: fix.horizontalAccuracy,
                          verticalAccuracy: fix.verticalAccuracy, course: fix.course, speed: fix.speed, timestamp: now)
    }

    nonisolated static func ahead(of c: CLLocationCoordinate2D, heading: Double, metres: Double) -> CLLocationCoordinate2D {
        let r = heading * .pi / 180, earth = 6_371_000.0
        let dLat = metres * cos(r) / earth
        let dLon = metres * sin(r) / (earth * cos(c.latitude * .pi / 180))
        return CLLocationCoordinate2D(latitude: c.latitude + dLat * 180 / .pi, longitude: c.longitude + dLon * 180 / .pi)
    }
    nonisolated static func renderFrame(_ job: MapRenderJob) -> (image: UIImage, jpeg: Data)? {
        let image = compose(job)
        // Smaller frames cross BLE faster: the link, not drawing, limits the frame rate.
        var jpeg = image.jpegData(compressionQuality: job.motion != nil ? 0.36 : 0.45)
        if let size = jpeg?.count, size > 14 * 1024 { jpeg = image.jpegData(compressionQuality: 0.35) }
        if let size = jpeg?.count, size > 20 * 1024 { jpeg = image.jpegData(compressionQuality: 0.28) }
        guard let jpeg, jpeg.count <= HUDWire.maxImage else { return nil }
        return (image, jpeg)
    }
    nonisolated static func compose(_ job: MapRenderJob) -> UIImage {
        let base = job.base
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        let ink: UIColor = base.light ? .systemBlue : .white
        let arrowInk = base.light
            ? UIColor(red: 185 / 255.0, green: 77 / 255.0, blue: 0, alpha: 1)
            : UIColor(red: 1, green: 158 / 255.0, blue: 40 / 255.0, alpha: 1)
        let margin = Int(job.motion?.margin ?? 0)
        let size = CGSize(width: HUDWire.imageWidth, height: HUDWire.imageHeight + 2 * margin)
        return UIGraphicsImageRenderer(size: size, format: format).image { renderer in
            let context = renderer.cgContext
            let focus = base.point(for: job.center)
            context.saveGState()
            context.translateBy(x: size.width / 2, y: size.height / 2)
            context.rotate(by: -(job.viewHeading - base.heading) * .pi / 180)
            context.scaleBy(x: job.scale, y: job.scale)
            context.translateBy(x: -focus.x, y: -focus.y)
            base.image.draw(at: .zero)
            if let path = job.routePath {
                context.addPath(path)
                context.setStrokeColor(ink.cgColor)
                context.setLineWidth(5 / job.scale)
                context.setLineCap(.round)
                context.setLineJoin(.round)
                context.strokePath()
            }
            if job.motion == nil, let location = job.location {
                let point = base.point(for: location.coordinate)
                context.translateBy(x: point.x, y: point.y)
                context.scaleBy(x: 1 / job.scale, y: 1 / job.scale)
                context.setFillColor((job.marker == .arrow ? arrowInk : ink).cgColor)
                context.setStrokeColor((base.light ? UIColor.white : UIColor.black).cgColor)
                context.setLineWidth(2)
                if job.marker == .arrow {
                    context.rotate(by: (location.course - base.heading) * .pi / 180)
                    context.move(to: CGPoint(x: 0, y: -11))
                    context.addLine(to: CGPoint(x: -8, y: 9))
                    context.addLine(to: CGPoint(x: 0, y: 5))
                    context.addLine(to: CGPoint(x: 8, y: 9))
                    context.closePath()
                } else {
                    context.addEllipse(in: CGRect(x: -7, y: -7, width: 14, height: 14))
                }
                context.drawPath(using: .fillStroke)
            }
            context.restoreGState()
            if let credit = base.attribution {
                let attribution = credit as NSString
                let style: [NSAttributedString.Key: Any] = [
                    .font: UIFont.systemFont(ofSize: 11, weight: .semibold), .foregroundColor: UIColor.white
                ]
                let bounds = attribution.size(withAttributes: style)
                UIColor.black.withAlphaComponent(0.8).setFill()
                renderer.fill(CGRect(x: 4, y: 82, width: bounds.width + 8, height: bounds.height + 4))
                attribution.draw(at: CGPoint(x: 8, y: 84), withAttributes: style)
            }
        }
    }
}
