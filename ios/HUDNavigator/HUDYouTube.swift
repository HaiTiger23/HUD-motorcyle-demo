import AVKit
import SwiftUI
import WebKit

/// YouTube's own embedded player. It plays only while it is visible, as YouTube requires.
@MainActor final class HUDYouTubePlayer: NSObject, ObservableObject, WKScriptMessageHandler, WKNavigationDelegate {
    enum Event { case playing, paused, ended, failed }
    @Published private(set) var playing = false
    var onEvent: ((Event) -> Void)?
    let web: WKWebView
    private var pageReady = false, waiting: String?

    override init() {
        let setup = WKWebViewConfiguration()
        setup.allowsInlineMediaPlayback = true
        setup.mediaTypesRequiringUserActionForPlayback = []     // started from the HUD
        web = WKWebView(frame: .zero, configuration: setup)
        super.init()
        web.isOpaque = false; web.backgroundColor = .black; web.scrollView.isScrollEnabled = false
        web.navigationDelegate = self
        setup.userContentController.add(self, name: "hud")
    }
    func load(_ url: URL) {
        let items = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems ?? []
        func value(_ name: String) -> String { items.first { $0.name == name }?.value ?? "" }
        // Both come from HUDAppWire.youTubeLink: letters, digits, "-" and "_" only.
        let command = "hudLoad('\(value("v"))','\(value("list"))')"
        if pageReady { web.evaluateJavaScript(command) }
        else { waiting = command; openPage() }
    }
    func toggle() { run("hudToggle()") }
    func pause() { run("hudPause()") }
    func close() {
        waiting = nil; pageReady = false; playing = false
        web.loadHTMLString("", baseURL: nil)
    }
    private func run(_ script: String) { if pageReady { web.evaluateJavaScript(script) } }
    private func openPage() {
        // YouTube refuses players that do not say which app they belong to (error 153).
        let app = "https://" + (Bundle.main.bundleIdentifier ?? "hud.connect").lowercased()
        web.loadHTMLString("""
        <!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
        <meta name="referrer" content="strict-origin-when-cross-origin">
        <style>html,body,#p{margin:0;width:100%;height:100%;background:#000;overflow:hidden}</style></head><body><div id="p"></div>
        <script src="https://www.youtube.com/iframe_api"></script><script>
        var player, tell=function(m){window.webkit.messageHandlers.hud.postMessage(m)};
        function onYouTubeIframeAPIReady(){player=new YT.Player('p',{width:'100%',height:'100%',
          playerVars:{playsinline:1,autoplay:1,rel:0,origin:'\(app)',widget_referrer:'\(app)'},
          events:{onReady:function(){tell('ready')},onError:function(e){tell('error'+e.data)},
          onStateChange:function(e){tell('state'+e.data)}}})}
        function hudLoad(v,l){if(v)player.loadVideoById(v);else player.loadPlaylist({listType:'playlist',list:l})}
        function hudToggle(){player.getPlayerState()==1?player.pauseVideo():player.playVideo()}
        function hudPause(){player.pauseVideo()}
        </script></body></html>
        """, baseURL: URL(string: app))
    }
    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
        guard let text = message.body as? String else { return }
        HUDDiagnostics.record("HUD YouTube: \(text.prefix(20))")
        switch text {
        case "ready":
            pageReady = true
            if let command = waiting { waiting = nil; web.evaluateJavaScript(command) }
        case "state1": playing = true; onEvent?(.playing)
        case "state2": playing = false; onEvent?(.paused)
        case "state0": playing = false; onEvent?(.ended)
        default: if text.hasPrefix("error") { playing = false; onEvent?(.failed) }
        }
    }
    func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) { onEvent?(.failed) }
    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) { pageReady = false; playing = false; onEvent?(.failed) }
}

private struct PlayerSurface: UIViewRepresentable {
    let web: WKWebView
    func makeUIView(context: Context) -> WKWebView { web }
    func updateUIView(_ view: WKWebView, context: Context) {}
}
/// Apple's own list of speakers and headsets.
private struct OutputPicker: UIViewRepresentable {
    func makeUIView(context: Context) -> AVRoutePickerView {
        let view = AVRoutePickerView(); view.tintColor = .white; view.activeTintColor = .systemBlue; return view
    }
    func updateUIView(_ view: AVRoutePickerView, context: Context) {}
}

@MainActor struct HUDPlayerView: View {
    @ObservedObject var apps: HUDApps
    @ObservedObject var player: HUDYouTubePlayer
    var body: some View {
        ZStack {
            Color.black.ignoresSafeArea()
            VStack(spacing: 22) {
                HStack {
                    Button("Đóng") { apps.closePlayer() }
                    Spacer()
                    Text("Loa phát").font(.footnote).foregroundStyle(.secondary)
                    OutputPicker().frame(width: 44, height: 44).accessibilityLabel("Chọn loa phát")
                }
                Spacer()
                PlayerSurface(web: player.web).aspectRatio(16 / 9, contentMode: .fit)
                Text(apps.playingTitle).font(.headline).multilineTextAlignment(.center).lineLimit(3)
                HStack(spacing: 48) {
                    Button { apps.step(-1) } label: { Image(systemName: "backward.fill") }.accessibilityLabel("Bài trước")
                    Button { player.toggle() } label: { Image(systemName: player.playing ? "pause.fill" : "play.fill").frame(width: 44) }
                        .accessibilityLabel(player.playing ? "Tạm dừng" : "Phát")
                    Button { apps.step(1) } label: { Image(systemName: "forward.fill") }.accessibilityLabel("Bài sau")
                }.font(.largeTitle)
                Spacer()
                Text("Giữ màn hình này mở để nhạc tiếp tục. Màn hình iPhone sẽ không tự khóa khi đang phát.")
                    .font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center)
            }.padding().foregroundStyle(.white)
        }.environment(\.colorScheme, .dark)
    }
}
