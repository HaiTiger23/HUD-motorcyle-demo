import Foundation
import AVFoundation

extension AIChatModel {
    func saveVoiceSettings() {
        UserDefaults.standard.set(spokenReplies,forKey:"hudAIReadReplies")
        UserDefaults.standard.set(voiceIdentifier,forKey:"hudAIVoice")
        UserDefaults.standard.set(speechProvider,forKey:"hudSpeechProvider")
        UserDefaults.standard.set(edgeVoice,forKey:"hudEdgeVoice")
        status="Đã lưu giọng đọc AI"
    }
    func stopSpeaking() { cancelLocal(); publishStatus("Đã dừng đọc") }
    func previewVoice() {
        guard !busy && !speaking else { return }
        saveVoiceSettings(); cancelLocal()
        guard beginBackgroundWork() else { return }
        speaking=true; bluetooth.speakerActive=true
        let token=generation
        work=Task { [weak self] in
            guard let self else { return }
            do {
                try await self.speakOnHUD("Xin chào, tôi là trợ lý HUD của bạn.")
                if token==self.generation { self.status="Đã phát giọng đọc thử trên HUD" }
            }
            catch { if token==self.generation { self.status=error.localizedDescription } }
            guard token==self.generation else { return }
            self.speaking=false; self.bluetooth.speakerActive=false; self.finishBackgroundIfIdle()
        }
    }
    func stopSpeech() {
        edgeSpeech.cancel()
        renderToken &+= 1; synthesizer.stopSpeaking(at:.immediate)
        renderTimer?.invalidate(); renderTimer=nil
        let rendering=renderContinuation; renderContinuation=nil; renderSamples=[]
        rendering?.resume(throwing:CancellationError())
        finishPlayback(.failure(CancellationError()))
        speaking=false; bluetooth.speakerActive=false
    }
    func speakOnHUD(_ text: String) async throws {
        guard bluetooth.voiceReady else { throw error("Chưa kết nối loa HUD") }
        var pcm: [Int16]
        if speechProvider=="edge" {
            do {
                pcm=try await renderEdgeSpeech(text)
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                try Task.checkCancellation()
                HUDDiagnostics.record("Edge TTS failed, falling back to Apple speech: \(error.localizedDescription)")
                pcm=try await renderSpeech(text)
            }
        } else {
            pcm=try await renderSpeech(text)
        }
        try Task.checkCancellation()
        guard !pcm.isEmpty, pcm.count<=720000 else { throw error("Giọng đọc quá dài") }
        let peak=pcm.reduce(0) { max($0,abs(Int($1))) }
        if peak>18000 {
            let gain=18000.0/Double(peak)
            pcm=pcm.map { Int16(Double($0)*gain) }
        }
        let id=UInt32.random(in:1...UInt32.max)
        audioPackets=[]
        var adpcmIndex=0
        for offset in stride(from:0,to:pcm.count,by:320) {
            guard let packet=HUDVoiceWire.playback(Array(pcm[offset..<min(offset+320,pcm.count)]),id:id,sequence:audioPackets.count,index:&adpcmIndex) else { throw error("Không mã hóa được giọng đọc") }
            audioPackets.append(packet)
        }
        playbackID=id; audioNext=0; audioConsumed=0; audioReady=false; audioEndQueued=false
        HUDDiagnostics.record("HUD speaker: start; samples=\(pcm.count); blocks=\(audioPackets.count)")
        try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<Void,Error>) in
            playbackContinuation=continuation
            playbackTimer=Timer.scheduledTimer(withTimeInterval:Double(pcm.count)/8000+15,repeats:false) { [weak self] _ in
                Task { @MainActor in self?.stopSpeech() }
            }
            let total=UInt32(pcm.count)
            bluetooth.sendVoice([HUDVoiceWire.command(0x40,session:id,payload:[0x40,0x1f,1]+(0..<4).map{UInt8(truncatingIfNeeded:total>>($0*8))})])
        }
    }
    func receivePlayback(_ data: Data) {
        guard data.count==8, playbackID != 0, HUDVoiceWire.session(data)==playbackID else { return }
        let count=Int(data[6]) | Int(data[7])<<8
        guard count<=audioNext else { finishPlayback(.failure(error("Sai xác nhận âm thanh"))); return }
        switch data[5] {
        case 0: audioReady=true; pumpPlayback()
        case 1:
            guard count>=audioConsumed else { return }
            audioConsumed=count; pumpPlayback()
        case 2:
            guard count==audioPackets.count else { finishPlayback(.failure(error("Thiếu âm thanh"))); return }
            HUDDiagnostics.record("HUD speaker: completed; blocks=\(count)")
            finishPlayback(.success(()))
        default:
            HUDDiagnostics.record("HUD speaker: playback failed")
            finishPlayback(.failure(error("Loa HUD bận hoặc luồng âm thanh bị gián đoạn")))
        }
    }
    func pumpPlayback() {
        guard audioReady, playbackID != 0 else { return }
        while audioNext<audioPackets.count && audioNext<audioConsumed+12 {
            bluetooth.sendVoice([audioPackets[audioNext]]); audioNext+=1
        }
        if audioNext==audioPackets.count && audioConsumed==audioPackets.count && !audioEndQueued {
            audioEndQueued=true; let count=audioPackets.count
            bluetooth.sendVoice([HUDVoiceWire.command(0x42,session:playbackID,payload:[UInt8(truncatingIfNeeded:count),UInt8(count>>8)])])
        }
    }
    func finishPlayback(_ result: Result<Void,Error>) {
        if case .failure = result, playbackID != 0 { bluetooth.sendVoice([HUDVoiceWire.command(0x43,session:playbackID)]) }
        playbackTimer?.invalidate(); playbackTimer=nil; playbackID=0; audioPackets=[]
        let continuation=playbackContinuation; playbackContinuation=nil; continuation?.resume(with:result)
    }
    func renderEdgeSpeech(_ text: String) async throws -> [Int16] {
        let data: Data
        do { data=try await edgeSpeech.synthesize(text,voice:edgeVoice) }
        catch {
            try Task.checkCancellation()
            throw self.error("Edge TTS chưa sẵn sàng. Kiểm tra Internet hoặc chọn giọng iPhone. \(error.localizedDescription)")
        }
        try Task.checkCancellation()
        let url=FileManager.default.temporaryDirectory.appendingPathComponent("hud-voice-\(UUID().uuidString).mp3")
        defer { try? FileManager.default.removeItem(at:url); renderSamples=[]; renderRate=0 }
        try data.write(to:url,options:[.atomic,.completeFileProtectionUntilFirstUserAuthentication])
        let file=try AVAudioFile(forReading:url)
        guard file.length>0,file.length<=Int64(file.processingFormat.sampleRate*90),
              let buffer=AVAudioPCMBuffer(pcmFormat:file.processingFormat,frameCapacity:AVAudioFrameCount(file.length)) else { throw error("Giọng đọc quá dài") }
        try file.read(into:buffer)
        guard let (samples,rate)=Self.copySpeech(buffer) else { throw error("Không giải mã được giọng Edge") }
        renderSamples=samples; renderRate=rate
        HUDDiagnostics.record("Edge TTS: decoded; samples=\(samples.count); rate=\(rate)")
        return try resampleSpeech()
    }
    func renderSpeech(_ text: String) async throws -> [Int16] {
        let utterance=AVSpeechUtterance(string:text)
        utterance.voice=AVSpeechSynthesisVoice(identifier:voiceIdentifier) ?? AVSpeechSynthesisVoice(language:"vi-VN")
        utterance.rate=AVSpeechUtteranceDefaultSpeechRate
        renderToken &+= 1; let token=renderToken
        renderSamples=[]; renderRate=0
        return try await withCheckedThrowingContinuation { continuation in
            renderContinuation=continuation
            renderTimer=Timer.scheduledTimer(withTimeInterval:20,repeats:false) { [weak self] _ in
                Task { @MainActor in self?.finishRender(.failure(self?.error("Giọng đọc chưa sẵn sàng") ?? CancellationError())) }
            }
            synthesizer.write(utterance) { [weak self] buffer in
                guard let pcm=buffer as? AVAudioPCMBuffer else { return }
                let ended=pcm.frameLength==0
                let copied=Self.copySpeech(pcm)
                DispatchQueue.main.async {
                    guard let self, token==self.renderToken, self.renderContinuation != nil else { return }
                    guard let (samples,rate)=copied else { self.finishRender(.failure(self.error("Định dạng giọng đọc chưa hỗ trợ"))); return }
                    if ended {
                        do { self.finishRender(.success(try self.resampleSpeech())) }
                        catch { self.finishRender(.failure(error)) }
                    } else {
                        if self.renderRate==0 { self.renderRate=rate }
                        guard rate==self.renderRate, self.renderSamples.count+samples.count<=Int(rate*90) else { self.finishRender(.failure(self.error("Giọng đọc quá dài"))); return }
                        self.renderSamples.append(contentsOf:samples)
                    }
                }
            }
        }
    }
    nonisolated static func copySpeech(_ pcm: AVAudioPCMBuffer) -> ([Float],Double)? {
        let frames=Int(pcm.frameLength),channels=Int(pcm.format.channelCount)
        if frames==0 { return ([],pcm.format.sampleRate) }
        guard channels>0 else { return nil }
        var samples=[Float](repeating:0,count:frames)
        for i in 0..<frames {
            for c in 0..<channels {
                let channel=pcm.format.isInterleaved ? 0 : c, index=pcm.format.isInterleaved ? i*channels+c : i
                if let floats=pcm.floatChannelData { samples[i]+=floats[channel][index]/Float(channels) }
                else if let integers=pcm.int16ChannelData { samples[i]+=Float(integers[channel][index])/32768/Float(channels) }
                else { return nil }
            }
        }
        return (samples,pcm.format.sampleRate)
    }
    func resampleSpeech() throws -> [Int16] {
        guard renderRate>0, !renderSamples.isEmpty,
              let inputFormat=AVAudioFormat(commonFormat:.pcmFormatFloat32,sampleRate:renderRate,channels:1,interleaved:false),
              let outputFormat=AVAudioFormat(commonFormat:.pcmFormatInt16,sampleRate:8000,channels:1,interleaved:false),
              let converter=AVAudioConverter(from:inputFormat,to:outputFormat) else { throw error("Không chuyển được âm thanh") }
        var offset=0,result=[Int16]()
        for _ in 0..<1000 {
            guard let output=AVAudioPCMBuffer(pcmFormat:outputFormat,frameCapacity:8192) else { throw error("Không tạo được bộ đệm loa") }
            var conversionError: NSError?
            let state=converter.convert(to:output,error:&conversionError) { requested,status in
                let count=min(Int(requested),self.renderSamples.count-offset)
                guard count>0 else { status.pointee = .endOfStream; return nil }
                guard let input=AVAudioPCMBuffer(pcmFormat:inputFormat,frameCapacity:AVAudioFrameCount(count)), let destination=input.floatChannelData?[0] else { status.pointee = .noDataNow; return nil }
                self.renderSamples.withUnsafeBufferPointer { source in
                    if let address=source.baseAddress { destination.update(from:address+offset,count:count) }
                }
                offset+=count; input.frameLength=AVAudioFrameCount(count); status.pointee = .haveData; return input
            }
            if let conversionError { throw conversionError }
            if let samples=output.int16ChannelData?[0] { result.append(contentsOf:UnsafeBufferPointer(start:samples,count:Int(output.frameLength))) }
            guard result.count<=720000 else { throw error("Giọng đọc quá dài") }
            if state == .endOfStream || (output.frameLength==0 && offset==renderSamples.count) { return result }
        }
        throw error("Không hoàn tất chuyển âm thanh")
    }
    func finishRender(_ result: Result<[Int16],Error>) {
        if case .failure = result { renderToken &+= 1; synthesizer.stopSpeaking(at:.immediate) }
        renderTimer?.invalidate(); renderTimer=nil
        let continuation=renderContinuation; renderContinuation=nil; renderSamples=[]
        continuation?.resume(with:result)
    }
}
