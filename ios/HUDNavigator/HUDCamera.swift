import AVFoundation
import CoreImage
import Photos
import SwiftUI
import UIKit

/// iPhone camera behind the HUD's viewfinder: small frames for the HUD, full photos for the library.
/// Session work runs on `queue`; everything the views and HUDApps see arrives on the main queue.
final class HUDCamera: NSObject, @unchecked Sendable {
    let session = AVCaptureSession()
    private let queue = DispatchQueue(label: "hud.camera", qos: .userInitiated)
    private let video = AVCaptureVideoDataOutput(), photo = AVCapturePhotoOutput()
    private let context = CIContext()
    private var position = AVCaptureDevice.Position.back
    private var rotation: AVCaptureDevice.RotationCoordinator?
    private var frameWanted = false             // queue only
    private var configured = false
    var onFrame: (@MainActor (Data) -> Void)?
    var onPhoto: (@MainActor (String?) -> Void)?     // nil: saved, otherwise what went wrong

    func start() { queue.async { [self] in
        if !configured {
            configured = true
            session.beginConfiguration()
            session.sessionPreset = .photo
            video.alwaysDiscardsLateVideoFrames = true
            video.setSampleBufferDelegate(self, queue: queue)
            if session.canAddOutput(video) { session.addOutput(video) }
            if session.canAddOutput(photo) { session.addOutput(photo) }
            useCamera()
            session.commitConfiguration()
        }
        if !session.isRunning { session.startRunning() }
    } }
    func stop() { queue.async { [self] in frameWanted = false; if session.isRunning { session.stopRunning() } } }
    func flip() { queue.async { [self] in
        position = position == .back ? .front : .back
        session.beginConfiguration(); useCamera(); session.commitConfiguration()
    } }
    func requestFrame() { queue.async { [self] in frameWanted = true } }
    func takePhoto() { queue.async { [self] in
        guard session.isRunning, let connection = photo.connection(with: .video) else { report("Máy ảnh chưa sẵn sàng"); return }
        turn(connection)
        photo.capturePhoto(with: AVCapturePhotoSettings(), delegate: self)
    } }

    private func useCamera() {
        session.inputs.forEach(session.removeInput)
        guard let device = AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: position),
              let input = try? AVCaptureDeviceInput(device: device), session.canAddInput(input) else { return }
        session.addInput(input)
        rotation = AVCaptureDevice.RotationCoordinator(device: device, previewLayer: nil)
    }
    /// Keeps the horizon level however the phone is held.
    private func turn(_ connection: AVCaptureConnection) {
        guard let angle = rotation?.videoRotationAngleForHorizonLevelCapture,
              connection.videoRotationAngle != angle, connection.isVideoRotationAngleSupported(angle) else { return }
        connection.videoRotationAngle = angle
    }
    private func report(_ problem: String?) {
        DispatchQueue.main.async { [self] in MainActor.assumeIsolated { onPhoto?(problem) } }
    }
    /// 320x240 picture. An upright one is centred left of the HUD's buttons.
    private func hudPicture(_ buffer: CVPixelBuffer) -> Data? {
        let image = CIImage(cvPixelBuffer: buffer), size = image.extent.size
        guard size.width > 0, size.height > 0 else { return nil }
        let scale = min(320 / size.width, 240 / size.height)
        let width = size.width * scale, height = size.height * scale
        let left = size.width < size.height ? (240 - width) / 2 : (320 - width) / 2
        let whole = CGRect(x: 0, y: 0, width: 320, height: 240)
        let framed = image.transformed(by: CGAffineTransform(scaleX: scale, y: scale))
            .transformed(by: CGAffineTransform(translationX: left, y: (240 - height) / 2))
            .composited(over: CIImage(color: .black)).cropped(to: whole)
        guard let picture = context.createCGImage(framed, from: whole) else { return nil }
        return UIImage(cgImage: picture).jpegData(compressionQuality: 0.4)
    }
}

extension HUDCamera: AVCaptureVideoDataOutputSampleBufferDelegate, AVCapturePhotoCaptureDelegate {
    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        turn(connection)
        guard frameWanted, let buffer = CMSampleBufferGetImageBuffer(sampleBuffer), let jpeg = hudPicture(buffer) else { return }
        frameWanted = false
        DispatchQueue.main.async { [self] in MainActor.assumeIsolated { onFrame?(jpeg) } }
    }
    func photoOutput(_ output: AVCapturePhotoOutput, didFinishProcessingPhoto photo: AVCapturePhoto, error: Error?) {
        guard error == nil, let data = photo.fileDataRepresentation() else { report("Chưa chụp được, thử lại"); return }
        PHPhotoLibrary.requestAuthorization(for: .addOnly) { [self] status in
            guard status == .authorized || status == .limited else { report("Cho phép lưu ảnh trong Cài đặt"); return }
            PHPhotoLibrary.shared().performChanges {
                PHAssetCreationRequest.forAsset().addResource(with: .photo, data: data, options: nil)
            } completionHandler: { [self] saved, _ in report(saved ? nil : "Chưa lưu được ảnh") }
        }
    }
}

struct HUDCameraPreview: UIViewRepresentable {
    final class Preview: UIView {
        override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
    }
    let session: AVCaptureSession
    func makeUIView(context: Context) -> Preview {
        let view = Preview()
        if let layer = view.layer as? AVCaptureVideoPreviewLayer { layer.session = session; layer.videoGravity = .resizeAspect }
        return view
    }
    func updateUIView(_ view: Preview, context: Context) {}
}
