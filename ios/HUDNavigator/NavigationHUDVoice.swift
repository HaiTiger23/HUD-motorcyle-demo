import Foundation
import MapKit
import CoreLocation
import UIKit

extension NavigationModel {
    var assistantNavigationContext: String {
        let state: String = searching ? "searching" : hudPreviewReady ? "preview" : preparing ? "planning" : hudSearchResults.isEmpty ? "none" : "results"
        let data: [String:Any] = ["context":hudChoiceContext,"state":state,
            "valid":hudSearchSession != nil && Date().timeIntervalSince(hudChoiceAt)<300,
            "destination":destinationName,
            "results":hudSearchResults.enumerated().map { ["number":$0.offset+1,"name":$0.element.name ?? "Điểm đến","address":String(Self.address(of: $0.element).prefix(180))] as [String:Any] }]
        guard let json=try? JSONSerialization.data(withJSONObject:data),let text=String(data:json,encoding:.utf8) else { return "{}" }
        return text
    }
    func performAssistantNavigation(_ intent: HUDNavigationIntent, voiceSession: UInt32) throws -> String {
        func rejected(_ text: String) -> NSError { NSError(domain:"HUD.Navigation",code:1,userInfo:[NSLocalizedDescriptionKey:text]) }
        guard intent.isAllowed(currentContext:hudChoiceContext,age:Date().timeIntervalSince(hudChoiceAt),
              hasSession:hudSearchSession != nil,resultsCount:hudSearchResults.count,searching:searching,
              previewReady:hudPreviewReady) else { throw rejected("Chưa có kết quả/tuyến phù hợp, hoặc lựa chọn đã thay đổi/hết hạn. Hãy tìm hoặc chọn lại địa điểm.") }
        guard bluetooth.voiceReady, voiceSession != 0 else { throw rejected("Hãy dùng mic trên HUD để chọn và xác nhận chuyến đi.") }
        switch intent {
        case .select(let index,_):
            guard !searching, hudSearchResults.indices.contains(index) else { throw rejected("Chưa có kết quả đó. Hãy tìm địa điểm trước.") }
            hudSearchSession=voiceSession
            let item=hudSearchResults[index]
            sendHUDSearch(voiceSession,phase:0,index:0,total:0,text:"Đang tính tuyến…")
            prepare(to:item)
            hudSelectionFromAI=true
            return "Đã chọn \(item.name ?? "địa điểm"). Đang tính tuyến; hãy chờ màn hình xác nhận rồi nói Bắt đầu hoặc bấm nút trên HUD."
        case .start:
            guard hudPreviewReady, route != nil, !preparing, !planning, bluetooth.ready,
                  let latest, abs(latest.timestamp.timeIntervalSinceNow)<10, latest.horizontalAccuracy>=0,
                  latest.horizontalAccuracy<=50 else { throw rejected("Chưa sẵn sàng bắt đầu. Hãy chờ tuyến và vị trí GPS mới, rồi xác nhận lại.") }
            hudSearchSession=voiceSession
            beginGuidance()
            guard navigating else { throw rejected("Chưa bắt đầu được chuyến đi.") }
            hudChoiceContext=UUID().uuidString; hudPreviewReady=false; hudSearchSession=nil
            sendHUDSearch(voiceSession,phase:4,index:0,total:0,text:"Đã bắt đầu dẫn đường")
            return "Đã bắt đầu dẫn đường đến \(destinationName)."
        }
    }
    func finishHistoryDelivery() {
        guard !bluetooth.voicePending,historyBackground != .invalid else { return }
        historyBackgroundEpoch=UUID()
        let task=historyBackground; historyBackground = .invalid
        UIApplication.shared.endBackgroundTask(task)
    }
    func publishHUDHistory() {
        guard bluetooth.voiceReady else { return }
        if historyBackground == .invalid {
            let epoch=historyBackgroundEpoch
            historyBackground=UIApplication.shared.beginBackgroundTask(withName:"HUD recent destinations") { [weak self] in
                guard let self,self.historyBackgroundEpoch==epoch,self.historyBackground != .invalid else { return }
                let task=self.historyBackground; self.historyBackground = .invalid; self.historyBackgroundEpoch=UUID()
                UIApplication.shared.endBackgroundTask(task)
            }
        }
        var combined: [SavedPlace] = []
        if let home = homePlace {
            combined.append(SavedPlace(name: "Nhà · \(home.name)", address: home.address, latitude: home.latitude, longitude: home.longitude))
        }
        if let work = workPlace {
            combined.append(SavedPlace(name: "Công ty · \(work.name)", address: work.address, latitude: work.latitude, longitude: work.longitude))
        }
        for place in recentPlaces where !combined.contains(where: { $0.id == place.id }) {
            combined.append(place)
            if combined.count >= 5 { break }
        }
        let trimmed = Array(combined.prefix(5))
        if hudHistoryPlaces != trimmed {
            hudHistoryPlaces = trimmed; hudHistoryToken = UInt32.random(in: 1...UInt32.max)
        }
        let token=(0..<4).map { UInt8(truncatingIfNeeded:hudHistoryToken >> ($0*8)) }
        var packets=[Data([0x56,navigating ? 1 : 0])]
        if hudHistoryPlaces.isEmpty { packets.append(Data([0x54]+token+[0,0])) }
        for (index,place) in hudHistoryPlaces.enumerated() {
            let text=HUDVoiceWire.bounded("\(place.name)\n\(place.address)",bytes:bluetooth.destinationTextLimit)
            packets.append(Data([0x54]+token+[UInt8(index),UInt8(hudHistoryPlaces.count)]+Array(text.utf8)))
        }
        bluetooth.sendVoice(packets)
        finishHistoryDelivery()
    }
    func handleHUDHistory(_ request: HUDHistoryRequest) {
        if request.action==0 { publishHUDHistory(); return }
        HUDDiagnostics.record("HUD history selection: index=\(request.index); tokenMatch=\(request.token==hudHistoryToken)")
        guard request.token==hudHistoryToken,hudHistoryPlaces.indices.contains(request.index),!navigating,!preparing,!planning else {
            sendHUDSearch(request.session,phase:3,index:0,total:0,text:"Lịch sử đã thay đổi hoặc đang tính tuyến. Hãy chọn lại.")
            publishHUDHistory(); return
        }
        hudSearchSession=request.session; hudSearchResults=hudHistoryPlaces.map { $0.mapItem }
        prepare(to:hudSearchResults[request.index])
        destinationAddress=hudHistoryPlaces[request.index].address
    }
    // Voice search is independent of the AI gateway.  The session is echoed
    // in every packet so an old MapKit response cannot open a newer search.
    func findFromHUDVoice(_ query: String, session: UInt32) {
        endHUDPreparationLocation()
        endHUDBackground()
        hudChoiceContext=UUID().uuidString; hudChoiceAt=Date(); hudPreviewReady=false
        revision += 1; directions?.cancel(); planning=false; preparing=false
        waitingToStart=false
        hudSearchSession=session; hudSearchResults=[]; search?.cancel(); search=nil; searching=false; results=[]
        let trimmed = query.trimmingCharacters(in: .whitespacesAndNewlines)
        guard trimmed.count >= 2 else {
            sendHUDSearch(session, phase: 3, index: 0, total: 0, text: "Không nghe rõ địa điểm. Hãy nói lại."); return
        }
        guard beginHUDBackground() else {
            sendHUDSearch(session,phase:3,index:0,total:0,text:"Mở HUD Connect rồi thử tìm lại."); return
        }
        sendHUDSearch(session, phase: 0, index: 0, total: 0, text: "Đang tìm \"\(trimmed)\"…")
        searching=true
        hudSearchTask?.cancel()
        hudSearchTask = Task { @MainActor [weak self] in
            guard let self else { return }
            // Same engine as the app's search box: Apple Maps suggestions first, then
            // a plain-language search nearby and nationwide.
            let (items, source) = await self.placeSearch(trimmed)
            guard !Task.isCancelled, self.hudSearchSession == session else { return }
            do {
                defer { self.finishHUDBackgroundIfIdle() }
                self.searching=false; self.hudSearchResults=Array(items.prefix(5)); self.results=self.hudSearchResults
                HUDDiagnostics.record("HUD destination search: query=\(trimmed); results=\(self.hudSearchResults.count); source=\(source); appState=\(UIApplication.shared.applicationState.rawValue)")
                guard !self.hudSearchResults.isEmpty else {
                    self.sendHUDSearch(session, phase: 3, index: 0, total: 0, text: "Không tìm thấy \"\(trimmed)\". Hãy nói tên khác."); return
                }
                for (index,item) in self.hudSearchResults.enumerated() {
                    let name=item.name ?? "Điểm đến"
                    let address=Self.address(of: item)
                    let distance: Int?
                    if let latest=self.latest, let location=item.placemark.location { distance=Int(location.distance(from:latest).rounded()) }
                    else { distance=nil }
                    let prefix=distance.map { $0>=1000 ? String(format:"%.1f km · ",Double($0)/1000) : "\($0) m · " } ?? ""
                    self.sendHUDSearch(session, phase: 1, index: index, total: self.hudSearchResults.count, text: "\(name)\n\(prefix)\(address)")
                }
            }
        }
    }
    func handleHUDSearchControl(session: UInt32, action: UInt8, index: UInt8) {
        HUDDiagnostics.record("HUD search control: action=\(action); sessionMatch=\(hudSearchSession == session); previewReady=\(hudPreviewReady); route=\(route != nil); preparing=\(preparing); appState=\(UIApplication.shared.applicationState.rawValue)")
        guard hudSearchSession == session else { return }
        switch action {
        case 0:
            endHUDBackground(); revision += 1; directions?.cancel()
            planning=false; preparing=false; waitingToStart=false
            endHUDPreparationLocation()
            hudChoiceContext=UUID().uuidString; hudPreviewReady=false
            search?.cancel(); search=nil; hudSearchResults=[]; hudSearchSession=nil; status="Đã hủy tìm trên HUD"
        case 1:
            guard !preparing, !planning, Int(index)<hudSearchResults.count else { return }
            prepare(to:hudSearchResults[Int(index)])
        case 2:
            guard hudPreviewReady, route != nil, !preparing else { return }; beginGuidance()
            if navigating { hudSearchSession=nil; hudPreviewReady=false; hudChoiceContext=UUID().uuidString }
        default: break
        }
    }
    func sendHUDSearch(_ session: UInt32, phase: UInt8, index: Int, total: Int, text: String) {
        HUDDiagnostics.record("HUD destination TX: phase=\(phase); index=\(index); total=\(total); voiceReady=\(bluetooth.voiceReady)")
        let bounded=HUDVoiceWire.bounded(text,bytes:bluetooth.destinationTextLimit)
        let id=[UInt8](0..<4).map { UInt8(truncatingIfNeeded: session >> ($0*8)) }
        bluetooth.sendVoice([Data([0x50] + id + [phase,UInt8(index),UInt8(total)] + Array(bounded.utf8))])
    }
}
