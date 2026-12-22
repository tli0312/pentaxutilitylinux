// The tools' models, made once at start, in the order the Mac's
// CameraSession makes them.

import Foundation

@CoreActor
public enum ToolModels {
    public private(set) static var liveView: LiveViewModel?
    public private(set) static var viewer: ViewerModel?

    static func all(_ session: Session) -> [CorePart] {
        let live = LiveViewModel(session: session)
        liveView = live
        let hotPixels = HotPixelModel(session: session)
        let dust = DustCheckModel(session: session)
        let photoInfo = PhotoInfoModel(session: session)
        let health = HealthLogModel(session: session, hotPixels: hotPixels, dust: dust)
        let star = StarFocusModel(session: session)
        let film = FilmScanModel(session: session)
        let fineTune = FineTuneModel(session: session)
        let lensTest = LensTestModel(session: session)
        let stack = FocusStackModel(session: session)
        let pixelShift = PixelShiftModel(session: session)
        let viewer = ViewerModel(session: session)
        self.viewer = viewer
        // The Mac's views read the session directly; here each tool publishes
        // its own state, so the tools that show the camera's controls publish
        // again when those change (a camera connecting, control mode, the lens).
        let watch = SessionWatch()
        session.publishListeners.append { [weak session] in
            guard let session else { return }
            let key = "\(session.canShoot)|\(session.liveViewActive)|"
                + session.controls.map { "\($0.kind):\($0.changeable):\($0.allowed.count):\($0.current)" }.joined(separator: ",")
            guard key != watch.key else { return }
            watch.key = key
            lensTest.publish()
            fineTune.publish()
            stack.publish()
            star.publish()
        }
        return [live, hotPixels, dust, photoInfo, health, star, film, fineTune, lensTest, stack, pixelShift, viewer]
    }
}

/// The last session state the shooting tools were published for.
@CoreActor
final class SessionWatch {
    var key = ""
}
