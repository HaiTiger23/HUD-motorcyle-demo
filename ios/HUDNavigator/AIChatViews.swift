import SwiftUI

/// Chat first: conversation + one input bar. Everything else lives behind the gear,
/// and every setting saves itself.
@MainActor struct AIChatView: View {
    @ObservedObject var ai: AIChatModel
    @ObservedObject var bluetooth: BluetoothLink
    @State private var typed=""
    @State private var showingSettings=false
    @FocusState private var inputFocused: Bool
    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment:.leading,spacing:14) {
                    HStack(spacing:8) {
                        Circle().fill(bluetooth.voiceReady ? Color.green : Color.orange).frame(width:8,height:8)
                        Text(bluetooth.voiceReady ? "Mic HUD sẵn sàng" : "Đang chờ HUD").font(.footnote.weight(.semibold))
                        Spacer()
                        if ai.speaking { Button("Dừng đọc",systemImage:"stop.fill",role:.destructive) { ai.stopSpeaking() }.font(.footnote) }
                    }
                    if !ai.permissionReady {
                        Button("Cho phép nhận dạng giọng nói",systemImage:"mic") { Task { _=await ai.authorize() } }
                            .buttonStyle(.borderedProminent)
                    }
                    if ai.question.isEmpty && ai.answer.isEmpty {
                        VStack(alignment:.leading,spacing:10) {
                            Text("Vuốt từ cạnh dưới HUD lên, giữ để nói, thả để gửi.").font(.subheadline)
                            ForEach(["Dừng nhạc","Tóm tắt thông báo","Đổi nền sáng"],id:\.self) { sample in
                                Button { typed=sample; inputFocused=true } label: {
                                    Text("“\(sample)”").font(.subheadline).padding(.horizontal,12).padding(.vertical,8)
                                        .background(Color(.tertiarySystemFill),in:Capsule())
                                }.buttonStyle(.plain)
                            }
                        }.foregroundStyle(.secondary).padding(.top,40)
                    } else {
                        if !ai.question.isEmpty {
                            Text(ai.question).padding(12).foregroundStyle(.white)
                                .background(Color.accentColor,in:RoundedRectangle(cornerRadius:18))
                                .frame(maxWidth:.infinity,alignment:.trailing)
                        }
                        if ai.busy { ProgressView().padding(.leading,6) }
                        if !ai.answer.isEmpty {
                            Text(ai.answer).textSelection(.enabled).padding(12)
                                .background(Color(.secondarySystemBackground),in:RoundedRectangle(cornerRadius:18))
                                .frame(maxWidth:.infinity,alignment:.leading)
                        }
                    }
                    if !ai.status.isEmpty && !ai.busy {
                        Text(ai.status).font(.caption).foregroundStyle(.secondary)
                    }
                }.padding(16)
            }
            .scrollDismissesKeyboard(.interactively)
            .safeAreaInset(edge:.bottom) {
                HStack(spacing:8) {
                    TextField("Hỏi AI…",text:$typed,axis:.vertical).lineLimit(1...4).focused($inputFocused)
                        .padding(.horizontal,14).padding(.vertical,10)
                        .background(Color(.tertiarySystemFill),in:RoundedRectangle(cornerRadius:20))
                    if ai.busy {
                        Button { ai.cancel() } label: { Image(systemName:"stop.circle.fill").font(.title) }
                            .tint(.red).accessibilityLabel("Hủy câu hỏi")
                    } else {
                        Button { ai.askTyped(typed); typed=""; inputFocused=false } label: { Image(systemName:"arrow.up.circle.fill").font(.title) }
                            .disabled(typed.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty).accessibilityLabel("Gửi")
                    }
                }.padding(.horizontal,12).padding(.vertical,8).background(.bar)
            }
            .navigationTitle("Trợ lý AI").navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement:.topBarTrailing) {
                    Button("Cài đặt AI",systemImage:"gearshape") { showingSettings=true }
                }
            }
            .sheet(isPresented:$showingSettings) { AISettingsView(ai:ai,bluetooth:bluetooth) }
        }
    }
}

private struct AISettingsView: View {
    @ObservedObject var ai: AIChatModel
    @ObservedObject var bluetooth: BluetoothLink
    @Environment(\.dismiss) private var dismiss
    @State private var key=""
    var body: some View {
        NavigationStack {
            Form {
                Section("Giọng đọc") {
                    Toggle("Đọc trả lời qua loa HUD",isOn:$ai.spokenReplies)
                    Picker("Nguồn",selection:$ai.speechProvider) {
                        Text("Edge TTS").tag("edge"); Text("Giọng iPhone").tag("apple")
                    }
                    if ai.speechProvider=="edge" {
                        Picker("Giọng",selection:$ai.edgeVoice) {
                            Text("Hoài My · Nữ").tag("vi-VN-HoaiMyNeural")
                            Text("Nam Minh · Nam").tag("vi-VN-NamMinhNeural")
                        }
                        Text("Tự động chuyển sang giọng iPhone nếu Edge TTS không khả dụng.").font(.caption2).foregroundStyle(.secondary)
                    } else {
                        Picker("Giọng",selection:$ai.voiceIdentifier) {
                            Text("Mặc định").tag("")
                            ForEach(ai.availableVoices,id:\.identifier) { Text("\($0.name) · \($0.language)").tag($0.identifier) }
                        }
                    }
                    Button("Nghe thử",systemImage:"play.circle") { ai.previewVoice() }.disabled(!bluetooth.voiceReady)
                }.disabled(ai.busy || ai.speaking)

                Section {
                    Picker("Nhà cung cấp",selection:Binding(get:{ ai.provider },set:{ ai.save(key:key); key=""; ai.selectProvider($0) })) {
                        Text("9router").tag("router"); Text("Gemini").tag("gemini")
                    }.pickerStyle(.segmented)
                    if !ai.isGemini {
                        TextField("Địa chỉ https://…/v1",text:$ai.endpoint).textInputAutocapitalization(.never).autocorrectionDisabled().keyboardType(.URL)
                    }
                    if !ai.savedKeyHint.isEmpty {
                        HStack {
                            Label("Key đã lưu \(ai.savedKeyHint)",systemImage:"checkmark.seal.fill").foregroundStyle(.green)
                            Spacer()
                            Button("Xóa",role:.destructive) { ai.clearKey() }.buttonStyle(.borderless)
                        }
                    }
                    HStack {
                        SecureField(ai.hasKey ? "Dán key mới để thay" : "Dán API key",text:$key)
                            .textInputAutocapitalization(.never).autocorrectionDisabled()
                            .onSubmit { ai.save(key:key); key="" }
                        Button("Lưu") { ai.save(key:key); key=""; Task { await ai.loadModels() } }
                            .buttonStyle(.borderedProminent).disabled(key.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty)
                    }
                    if ai.models.isEmpty {
                        TextField("Model",text:$ai.model).textInputAutocapitalization(.never).autocorrectionDisabled()
                    } else {
                        Picker("Model",selection:$ai.model) {
                            Text("Chọn…").tag("")
                            ForEach(ai.models,id:\.self) { Text($0).tag($0) }
                        }
                    }
                    Button { ai.save(key:key); key=""; Task { await ai.loadModels() } } label: {
                        HStack { Text("Tải danh sách model"); Spacer(); if ai.loadingModels { ProgressView() } }
                    }.disabled(ai.loadingModels || ai.busy)
                } header: { Text("Kết nối AI") }
                footer: {
                    VStack(alignment:.leading,spacing:4) {
                    Text(ai.status).foregroundStyle(.primary)
                    if ai.isGemini {
                        Text("Lấy API key miễn phí ở aistudio.google.com/apikey. Mặc định gemini-3.5-flash-lite: nhanh, miễn phí 500 lượt/ngày; Gemma miễn phí nhưng chậm (30–60 giây); nếu dùng Gemma nên chọn gemma-4-26b-a4b-it, nhanh hơn bản 31b. Key lưu trong Keychain của iPhone.")
                    } else { Text("Key lưu trong Keychain của iPhone.") }
                    }
                }

                Section {
                    NavigationLink("Hướng dẫn cho AI (prompt)") { AIPromptView(ai:ai) }
                }
            }
            .navigationTitle("Cài đặt AI").navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement:.confirmationAction) { Button("Xong") { dismiss() } } }
            .onChange(of:ai.spokenReplies) { _,_ in ai.saveVoiceSettings() }
            .onChange(of:ai.speechProvider) { _,_ in ai.saveVoiceSettings() }
            .onChange(of:ai.edgeVoice) { _,_ in ai.saveVoiceSettings() }
            .onChange(of:ai.voiceIdentifier) { _,_ in ai.saveVoiceSettings() }
            .onChange(of:ai.model) { _,_ in ai.save(key:"") }
            .onDisappear { ai.save(key:key); key="" }
        }
    }
}

private struct AIPromptView: View {
    @ObservedObject var ai: AIChatModel
    var body: some View {
        Form {
            Section {
                TextEditor(text:$ai.systemPrompt).frame(minHeight:260)
            } footer: { Text("Tự lưu khi quay lại. Đổi prompt sẽ bắt đầu cuộc trò chuyện mới.") }
            Section {
                Button("Khôi phục mặc định",role:.destructive) { ai.systemPrompt=AIChatModel.defaultPrompt }
            }
        }
        .navigationTitle("Prompt").navigationBarTitleDisplayMode(.inline)
        .onDisappear { ai.savePrompt() }
        .disabled(ai.busy)
    }
}
