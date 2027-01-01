import Foundation

@main
struct ReceivingControlTests {
    static func main() {
        let control = ReceivingControl()
        var starts=0,stops=0
        control.onStart={starts+=1};control.onStop={stops+=1}
        control.request(true);control.request(true)
        precondition(starts==1 && control.phase == .starting)
        let revision=control.revision;control.didStart();control.request(true)
        precondition(starts==1 && control.phase == .on && control.revision==revision)
        control.request(false);control.request(false)
        precondition(stops==1 && control.phase == .stopping)
        control.request(true)
        precondition(starts==1 && control.phase == .stopping && control.desired)
        control.didStop()
        precondition(starts==2 && control.phase == .starting)
        control.request(false);control.didStart()
        precondition(stops==2 && control.phase == .stopping && !control.desired)
        control.didStop();precondition(control.phase == .off)
        control.request(true);control.didStop(error:"synthetic failure")
        precondition(starts==3 && !control.desired && control.failure != nil && control.phase == .off)
        control.request(true);precondition(starts==4 && control.failure==nil)
        control.didStart();control.fail("synthetic watchdog")
        precondition(stops==3 && control.phase == .stopping && !control.desired)
        control.didStop(error:control.failure);precondition(control.phase == .off && starts==4)
        control.request(false);precondition(control.failure==nil && stops==3)
        precondition(ReceivingControl.confirmedExit(status: 0, normal: true, restored: true))
        precondition(!ReceivingControl.confirmedExit(status: 0, normal: true, restored: false))
        precondition(!ReceivingControl.confirmedExit(status: 4, normal: true, restored: true))
        precondition(!ReceivingControl.confirmedExit(status: 0, normal: false, restored: true))
        testDisconnectAutoStop()
        print("PASS: idempotent on/off, restart waits for restoration, superseded startup, failure/retry and watchdog shutdown")
    }

    static func testDisconnectAutoStop() {
        let control = ReceivingControl()
        var shutdowns = 0
        control.onStop = { shutdowns += 1 }
        func snapshot(_ connected: Bool, _ attempt: UInt32, at now: TimeInterval) {
            control.observeSources(connected: connected, connectionAttempt: attempt, now: now)
        }

        precondition(control.autoStopEnabled)
        control.request(true)
        control.didStart()
        snapshot(false, 0, at: 0)
        snapshot(false, 0, at: 60)
        precondition(control.phase == .on)

        snapshot(true, 1, at: 61)
        snapshot(true, 1, at: 120) // Still connected while playback is paused.
        snapshot(false, 1, at: 121)
        snapshot(false, 2, at: 140) // New ACL request during handover.
        snapshot(false, 2, at: 141)
        snapshot(true, 2, at: 145)
        snapshot(true, 2, at: 180)
        precondition(shutdowns == 0)

        snapshot(false, 2, at: 181)
        control.autoStopEnabled = false
        snapshot(false, 2, at: 202)
        precondition(control.phase == .on)
        control.autoStopEnabled = true
        snapshot(false, 2, at: 203)
        snapshot(false, 2, at: 222.99)
        precondition(shutdowns == 0)
        snapshot(false, 2, at: 223)
        snapshot(false, 2, at: 240)
        precondition(shutdowns == 1 && control.phase == .stopping && !control.desired)

        control.didStop()
        control.request(true)
        control.didStart()
        snapshot(false, 0, at: 300)
        snapshot(false, 0, at: 330)
        precondition(shutdowns == 1 && control.phase == .on)
        print("PASS: auto-stop waits for first connection, respects pause and handover, cancels on reconnect/disable, stops once and resets between sessions")
    }
}
