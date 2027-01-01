import Foundation

enum ReceiveCommand: String {
    case on, off, toggle, status
}

/// Single desired state for menu and automation. A new start waits for restoration.
final class ReceivingControl {
    enum Phase: String { case off, starting, on, stopping }
    private(set) var phase: Phase = .off
    private(set) var desired = false
    private(set) var revision: UInt64 = 0
    private(set) var failure: String?
    static func confirmedExit(status: Int32, normal: Bool, restored: Bool) -> Bool {
        normal && status == 0 && restored
    }
    static let disconnectGrace: TimeInterval = 20
    var autoStopEnabled = true {
        didSet { if !autoStopEnabled { disconnectDeadline = nil } }
    }
    private var sawAudioSource = false
    private var disconnectDeadline: TimeInterval?
    private var lastConnectionAttempt: UInt32?
    var onStart: (() -> Void)?
    var onStop: (() -> Void)?
    var onChange: (() -> Void)?

    func request(_ enabled: Bool) {
        if desired != enabled || failure != nil { revision &+= 1 }
        desired = enabled; failure = nil
        reconcile()
    }
    func toggle() { request(!desired) }
    func didStart() {
        if phase == .starting { phase = .on }
        reconcile()
    }
    func didStop(error: String? = nil) {
        phase = .off
        if let error = error { failure = error; desired = false; revision &+= 1 }
        reconcile()
    }
    func fail(_ message: String) {
        failure = message; desired = false; revision &+= 1
        reconcile()
    }
    // Source snapshots include connected but paused devices. An admitted ACL
    // attempt extends the grace period while the next audio link is setting up.
    func observeSources(connected: Bool, connectionAttempt: UInt32, now: TimeInterval) {
        guard phase == .on else { return }
        let newAttempt = lastConnectionAttempt != connectionAttempt
        lastConnectionAttempt = connectionAttempt
        if connected {
            sawAudioSource = true
            disconnectDeadline = nil
            return
        }
        guard sawAudioSource, autoStopEnabled else { return }
        if newAttempt || disconnectDeadline == nil {
            disconnectDeadline = now + Self.disconnectGrace
        } else if let deadline = disconnectDeadline, now >= deadline {
            request(false)
        }
    }

    private func resetDisconnectTracking() {
        sawAudioSource = false
        disconnectDeadline = nil
        lastConnectionAttempt = nil
    }

    private func reconcile() {
        if desired && phase == .off {
            resetDisconnectTracking()
            phase = .starting; onStart?()
        } else if !desired && (phase == .on || phase == .starting) {
            resetDisconnectTracking()
            phase = .stopping; onStop?()
        }
        onChange?()
    }
}
