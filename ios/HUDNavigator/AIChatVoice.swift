import Foundation
import Speech
import UIKit

extension AIChatModel {
    func refreshAuthorization() {
        permissionReady=SFSpeechRecognizer.authorizationStatus() == .authorized
        HUDDiagnostics.record("HUD AI speech: authorization=\(SFSpeechRecognizer.authorizationStatus().rawValue)")
    }
    func authorize() async -> Bool {
        let existing=SFSpeechRecognizer.authorizationStatus()
        if existing != .notDetermined {
            permissionReady=existing == .authorized
            if !permissionReady { status="Cho phép nhận dạng giọng nói trong Cài đặt iPhone" }
            return permissionReady
        }
        guard UIApplication.shared.applicationState != .background else {
            status="Mở HUD Connect để cấp quyền nhận dạng lần đầu"; return false
        }
        let permission=await withCheckedContinuation { continuation in
            SFSpeechRecognizer.requestAuthorization { continuation.resume(returning:$0) }
        }
        permissionReady=permission == .authorized
        if !permissionReady { status="Cho phép nhận dạng giọng nói trong Cài đặt iPhone" }
        return permissionReady
    }
    func publishStatus(_ text: String) {
        status=text
        if session != 0 { bluetooth.sendVoiceText(HUDVoiceWire.bounded(text,bytes:127),session:session,field:0) }
    }
    func phase(_ state: UInt8) {
        if session != 0 { bluetooth.sendVoice([HUDVoiceWire.command(0x11,session:session,payload:[state])]) }
    }
    func cancelLocal(finishBackground: Bool = true) {
        finishTool(.failure(CancellationError()))
        generation &+= 1; work?.cancel(); work=nil
        for segment in segments.values { segment.task?.cancel() }
        segments=[:]; rollover?.cancel(); rollover=nil; rolling=false; pendingAudio=[]
        timer?.invalidate(); bluetooth.voiceActive=false; busy=false
        bluetooth.discardQueuedVoice()
        stopSpeech()
        if finishBackground { endBackgroundWork() }
    }
    func cancel() { cancelLocal(); phase(0); status="Đã hủy câu hỏi" }
    func fail(_ message: String) {
        HUDDiagnostics.record("HUD AI failed: provider=\(provider); model=\(model); error=\(message)")
        cancelLocal(finishBackground:false)
        if session != 0 && !question.isEmpty { bluetooth.sendVoiceText(HUDVoiceWire.bounded(question,bytes:4095),session:session,field:1) }
        publishStatus(message); phase(4)
        finishBackgroundIfIdle()
    }
    func deadline(_ seconds: Double, message: String) {
        timer?.invalidate()
        timer=Timer.scheduledTimer(withTimeInterval:seconds,repeats:false) { [weak self] _ in
            Task { @MainActor in self?.fail(message) }
        }
    }
    func receive(_ data: Data) {
        if data.first==0x55 {
            if let request=HUDHistoryRequest(data) { navigation.handleHUDHistory(request) }
            return
        }
        if data.first==0x57 {
            if let poi=HUDQuickPOIRequest(data) { navigation.findFromHUDVoice(poi.query,session:poi.session) }
            return
        }
        if data.first==0xB1 { receivePlayback(data); return }
        if data.first==0xB0 { receiveTool(data); return }
        if data.count==7, data[0]==0x52, let id=HUDVoiceWire.session(data) {
            navigation.handleHUDSearchControl(session:id,action:data[5],index:data[6]); return
        }
        guard let id=HUDVoiceWire.session(data) else { return }
        if data.first==0xA0 {
            guard (data.count==8 || data.count==9), data[5]==0x80, data[6]==0x3e, data[7]==1,
                  (data.count==8 || data[8]<=2) else { return }
            cancelLocal(); session=id; busy=true; bluetooth.voiceActive=true
            voicePurpose=data.count==9 ? data[8] : 0
            HUDDiagnostics.record("HUD speech session: purpose=\(voicePurpose); appState=\(UIApplication.shared.applicationState.rawValue)")
            expectedSequence=0; sampleCount=0; ended=false; transcriptSubmitted=false; liveSentText=""; liveSentAt = .distantPast; question=""; answer=""
            nextSegment=0; nextCommit=0; committedText=""
            guard beginBackgroundWork() else { return }
            let token=generation
            work=Task { [weak self] in await self?.beginSpeech(token:token) }
            return
        }
        guard id==session, busy else { return }
        if data.first==0xA1 {
            guard !ended, let decoded=HUDVoiceWire.decode(data), decoded.sequence==(expectedSequence & 0xffff) else {
                fail("Thiếu gói âm thanh. Hãy nói lại."); return
            }
            if let segment=segments[currentSegment], segment.samples>=44*16000 {
                sealSegment(currentSegment)
            }
            expectedSequence+=1; sampleCount+=decoded.samples.count
            lastAudioAt=ProcessInfo.processInfo.systemUptime
            if let segment=segments[currentSegment], !segment.final, segment.closedAt==nil {
                appendSamples(decoded.samples,to:segment)
            } else {
                guard pendingAudio.count+decoded.samples.count<=12*16000 else {
                    fail("Dịch vụ nhận dạng phản hồi chậm. Hãy thử lại."); return
                }
                pendingAudio += decoded.samples
            }
        } else if data.first==0xA2 {
            guard data.count==7, Int(data[5]) | Int(data[6])<<8 == (expectedSequence & 0xffff), sampleCount>=1600 else {
                fail("Câu nói quá ngắn hoặc thiếu âm thanh. Hãy thử lại."); return
            }
            ended=true; bluetooth.voiceActive=false
            if let segment=segments[currentSegment], segment.samples==0 {
                segments.removeValue(forKey:currentSegment); segment.task?.cancel()
            } else { sealSegment(currentSegment) }
            publishStatus("Đang nhận dạng câu nói…")
            deadline(12,message:"Chưa nhận ra câu nói. Hãy thử lại.")
            finishTranscriptIfReady()
        } else if data.first==0xA3 { cancelLocal(); status="Đã hủy thu âm" }
    }
    func beginSpeech(token: Int) async {
        guard await authorize(), token==generation else {
            if token==generation { fail("Cho phép nhận dạng giọng nói trên iPhone") }
            return
        }
        guard startSegment(token:token) else { return }
        lastAudioAt=ProcessInfo.processInfo.systemUptime
        timer?.invalidate()
        timer=Timer.scheduledTimer(withTimeInterval:1,repeats:true) { [weak self] _ in
            Task { @MainActor in
                guard let self, token==self.generation, !self.ended else { return }
                let now=ProcessInfo.processInfo.systemUptime
                if now-self.lastAudioAt>5 || self.segments.values.contains(where:{ $0.closedAt.map { now-$0>12 } ?? false }) {
                    self.fail("Luồng nhận dạng bị gián đoạn. Hãy thử lại.")
                }
            }
        }
        publishStatus("Đang nghe từ mic trên HUD...")
        bluetooth.sendVoice([HUDVoiceWire.command(0x10,session:session)])
    }
    @discardableResult private func startSegment(token: Int) -> Bool {
        guard let recognizer=SFSpeechRecognizer(locale:Locale(identifier:"vi-VN")), recognizer.isAvailable else {
            fail("Nhận dạng tiếng Việt chưa sẵn sàng. Kiểm tra mạng iPhone."); return false
        }
        let id=nextSegment; nextSegment+=1; currentSegment=id
        HUDDiagnostics.record("HUD AI speech: segment=\(id)")
        let segment=SpeechSegment(recognizer)
        segment.request.shouldReportPartialResults=true; segment.request.taskHint = .dictation
        // Server recognition: forcing the on-device model in the background stalled
        // Vietnamese requests (no result, no error) on this iPhone.
        segment.request.requiresOnDeviceRecognition=false
        segments[id]=segment
        segment.task=recognizer.recognitionTask(with:segment.request) { [weak self] result,error in
            Task { @MainActor in
                guard let self, token==self.generation, !self.transcriptSubmitted,
                      let segment=self.segments[id], !segment.final else { return }
                if let result {
                    segment.text=result.bestTranscription.formattedString
                    if result.isFinal {
                        segment.final=true
                        segment.task?.cancel()
                        if self.currentSegment==id && (!self.ended || !self.pendingAudio.isEmpty) { self.rollSpeech(token:token) }
                    }
                    self.commitSegments()
                    self.finishTranscriptIfReady()
                } else if let error {
                    let ns=error as NSError
                    HUDDiagnostics.record("HUD speech error: domain=\(ns.domain); code=\(ns.code); appState=\(UIApplication.shared.applicationState.rawValue)")
                    if ns.domain=="kAFAssistantErrorDomain" && ns.code==1110 && segment.text.isEmpty {
                        segment.final=true; segment.task?.cancel()
                        if self.currentSegment==id && (!self.ended || !self.pendingAudio.isEmpty) { self.rollSpeech(token:token) }
                        self.commitSegments(); self.finishTranscriptIfReady()
                    } else { self.fail("Chưa nhận ra câu nói. Kiểm tra mạng và thử lại.") }
                }
            }
        }
        return true
    }
    func sealSegment(_ id: Int) {
        guard let segment=segments[id], segment.closedAt==nil, !segment.final else { return }
        segment.closedAt=ProcessInfo.processInfo.systemUptime
        segment.request.endAudio()
    }
    func appendSamples(_ samples: [Int16], to segment: SpeechSegment) {
        guard !samples.isEmpty else { return }
        let format=AVAudioFormat(commonFormat:.pcmFormatFloat32,sampleRate:16000,channels:1,interleaved:false)!
        guard let buffer=AVAudioPCMBuffer(pcmFormat:format,frameCapacity:AVAudioFrameCount(samples.count)),
              let output=buffer.floatChannelData?[0] else { fail("Không tạo được bộ đệm âm thanh"); return }
        buffer.frameLength=AVAudioFrameCount(samples.count)
        for i in samples.indices { output[i]=Float(samples[i])/32768 }
        segment.samples+=samples.count; segment.request.append(buffer)
    }
    func rollSpeech(token: Int) {
        guard !rolling else { return }
        rolling=true
        rollover=Task { [weak self] in
            // Let the completed task relinquish the speech service. Audio
            // arriving meanwhile is buffered rather than dropped.
            try? await Task.sleep(for:.milliseconds(120))
            guard let self, token==self.generation, !Task.isCancelled else { return }
            self.rolling=false
            if self.ended && self.pendingAudio.isEmpty { self.finishTranscriptIfReady(); return }
            guard self.startSegment(token:token), let segment=self.segments[self.currentSegment] else { return }
            let buffered=self.pendingAudio; self.pendingAudio=[]
            print("HUD AI speech: bufferedSamples=\(buffered.count)")
            self.appendSamples(buffered,to:segment)
            if self.ended { self.sealSegment(self.currentSegment) }
        }
    }
    func commitSegments() {
        while let segment=segments[nextCommit], segment.final {
            let text=segment.text.trimmingCharacters(in:.whitespacesAndNewlines)
            if !text.isEmpty { committedText += (committedText.isEmpty ? "" : " ")+text }
            segments.removeValue(forKey:nextCommit); nextCommit+=1
        }
        question=([committedText]+segments.keys.sorted().compactMap { segments[$0]?.text })
            .filter { !$0.isEmpty }.joined(separator:" ")
        // Show the words on the HUD while the user is still speaking (throttled).
        if session != 0, !transcriptSubmitted, !question.isEmpty, question != liveSentText,
           Date().timeIntervalSince(liveSentAt) > 0.4 {
            liveSentText=question; liveSentAt=Date()
            bluetooth.sendVoiceText(HUDVoiceWire.bounded(question,bytes:4095),session:session,field:1)
        }
    }
    func finishTranscriptIfReady() {
        if ended && segments.isEmpty && pendingAudio.isEmpty && !rolling && !transcriptSubmitted { completeTranscript(committedText) }
    }
    func completeTranscript(_ text: String) {
        guard busy, !transcriptSubmitted else { return }
        transcriptSubmitted=true
        HUDDiagnostics.record("HUD AI speech: finishedSegments=\(nextCommit); samples=\(sampleCount); blocks=\(expectedSequence)")
        timer?.invalidate()
        let question=text.trimmingCharacters(in:.whitespacesAndNewlines)
        guard !question.isEmpty else { fail("Không nghe rõ câu hỏi. Hãy thử lại."); return }
        self.question=question
        bluetooth.sendVoiceText(HUDVoiceWire.bounded(question,bytes:4095),session:session,field:1)
        if voicePurpose == 1 {
            publishStatus("Đang tìm địa điểm…"); phase(3); busy=false; bluetooth.voiceActive=false
            navigation.findFromHUDVoice(question,session:session)
            finishBackgroundIfIdle()
            return
        }
        if voicePurpose == 2 {
            publishStatus("Đang tìm trên YouTube…"); phase(3); busy=false; bluetooth.voiceActive=false
            onYouTubeSearch?(question)
            finishBackgroundIfIdle()
            return
        }
        let token=generation
        work=Task { [weak self] in await self?.ask(question,token:token) }
    }
    func performTool(_ action: HUDAssistantAction) async throws -> String {
        guard bluetooth.voiceReady else { throw error("Chưa kết nối kênh AI với HUD") }
        try Task.checkCancellation()
        let id=UInt32.random(in:1...UInt32.max)
        return try await withCheckedThrowingContinuation { continuation in
            toolAssembly=HUDToolAssembly(id:id); toolContinuation=continuation; toolName=action.name
            HUDDiagnostics.record("HUD AI tool: requested=\(action.name)")
            toolTimer=Timer.scheduledTimer(withTimeInterval:10,repeats:false) { [weak self] _ in
                Task { @MainActor in
                    guard let self else { return }
                    self.finishTool(.failure(self.error("Chưa nhận được kết quả từ HUD. Kiểm tra trạng thái trước khi thử lại.")))
                }
            }
            bluetooth.sendVoice([action.packet(id:id)])
        }
    }
    func receiveTool(_ data: Data) {
        guard var assembly=toolAssembly, HUDVoiceWire.session(data)==assembly.id else { return }
        do {
            let result=try assembly.feed(data); toolAssembly=assembly
            if let result {
                HUDDiagnostics.record("HUD AI tool: completed=\(toolName); success=\(result.success)")
                finishTool(.success(result.text))
            }
        } catch { finishTool(.failure(error)) }
    }
    func finishTool(_ result: Result<String,Error>) {
        toolTimer?.invalidate(); toolTimer=nil; toolAssembly=nil
        let continuation=toolContinuation; toolContinuation=nil
        continuation?.resume(with:result)
    }
}
