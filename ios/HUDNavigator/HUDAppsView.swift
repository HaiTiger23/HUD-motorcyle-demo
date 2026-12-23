import SwiftUI

/// Everything the HUD's own apps need from the iPhone, on one page.
@MainActor struct HUDAppsView: View {
    @ObservedObject var apps: HUDApps
    @ObservedObject var bluetooth: BluetoothLink
    @State private var link = ""
    @State private var adding = false
    @State private var key = ""
    var body: some View {
        NavigationStack {
            List {
                if apps.ringing {
                    Button("Dừng chuông tìm iPhone", systemImage: "bell.slash.fill", role: .destructive) { apps.stopRinging(tellHUD: true) }
                        .font(.headline)
                }
                if !bluetooth.ready { Label("Chưa kết nối HUD", systemImage: "antenna.radiowaves.left.and.right.slash").foregroundStyle(.orange) }
                Section {
                    Toggle("Mở thẳng trong app YouTube", isOn: $apps.openInYouTubeApp)
                    ForEach(apps.videos) { video in
                        Button { apps.play(video) } label: { Label(video.title, systemImage: "play.rectangle.fill").lineLimit(2) }
                            .foregroundStyle(.primary)
                    }.onDelete(perform: apps.removeVideos).onMove(perform: apps.moveVideos)
                    HStack {
                        TextField("Dán đường dẫn YouTube", text: $link).keyboardType(.URL)
                            .textInputAutocapitalization(.never).autocorrectionDisabled()
                        Button("Thêm") {
                            adding = true
                            Task { if await apps.addVideo(link) { link = "" }; adding = false }
                        }.disabled(link.isEmpty || adding)
                    }
                    if !apps.videoNote.isEmpty { Text(apps.videoNote).font(.footnote).foregroundStyle(.orange) }
                } header: { Text("YouTube") } footer: {
                    Text("Bấm bài trên HUD là mở thẳng app YouTube trên iPhone khi HUD Connect đang mở. Nếu iPhone khóa hoặc ở app khác, chạm vào thông báo để mở thẳng YouTube.")
                }
                Section {
                    if apps.searchKeySaved {
                        Label("Đã có khóa dự phòng", systemImage: "checkmark.circle.fill").foregroundStyle(.green)
                        Button("Xóa khóa", role: .destructive) { apps.saveSearchKey("") }
                    } else {
                        SecureField("Khóa YouTube Data API (tùy chọn)", text: $key)
                        Button("Lưu khóa") { apps.saveSearchKey(key); key = "" }.disabled(key.isEmpty)
                        Link("Tạo khóa miễn phí", destination: URL(string: "https://console.cloud.google.com/apis/library/youtube.googleapis.com")!)
                    }
                } header: { Text("Tìm nhạc bằng giọng nói") } footer: {
                    Text("Trên HUD, mở YouTube, giữ nút Mic và nói tên bài — tìm được trực tiếp không cần tạo khóa. Khóa API chỉ là tùy chọn dự phòng.")
                }
                Section {
                    if apps.remindersAllowed { Label("Đang đồng bộ với HUD", systemImage: "checkmark.circle.fill").foregroundStyle(.green) }
                    else { Button("Cho phép đọc Lời nhắc") { Task { await apps.allowReminders() } } }
                } header: { Text("Nhắc việc") } footer: { Text("Nếu trước đó bạn đã từ chối, bật lại trong Cài đặt › HUD Connect › Lời nhắc.") }
                Section {
                    Button("Cho phép gửi thông báo") { apps.askForNotices() }
                } header: { Text("Máy ảnh và Tìm iPhone") } footer: {
                    Text("Máy ảnh chỉ chạy khi HUD Connect đang mở trên màn hình. Khi app ở nền, HUD gửi thông báo để bạn chạm mở. Chuông tìm iPhone to theo mức âm lượng đang đặt.")
                }
            }.navigationTitle("Ứng dụng HUD")
        }
    }
}

/// Shown while the HUD is the viewfinder, so it is always visible that the camera is on.
@MainActor struct HUDCameraView: View {
    @ObservedObject var apps: HUDApps
    var body: some View {
        ZStack(alignment: .bottom) {
            Color.black.ignoresSafeArea()
            HUDCameraPreview(session: apps.camera.session).ignoresSafeArea()
            VStack(spacing: 14) {
                Text(apps.cameraNote.isEmpty ? "HUD đang xem máy ảnh này" : apps.cameraNote)
                    .font(.subheadline.weight(.semibold)).foregroundStyle(.white)
                    .padding(.horizontal, 14).padding(.vertical, 8).background(.black.opacity(0.6), in: Capsule())
                HStack(spacing: 44) {
                    Button("Đóng") { apps.closeCamera() }.foregroundStyle(.white)
                    Button { apps.takePhoto() } label: { Circle().fill(.white).frame(width: 68, height: 68) }.accessibilityLabel("Chụp ảnh")
                    Button { apps.camera.flip() } label: { Image(systemName: "arrow.triangle.2.circlepath.camera").font(.title2) }
                        .foregroundStyle(.white).accessibilityLabel("Đổi camera")
                }
            }.padding(.bottom, 30)
        }.statusBarHidden()
    }
}
