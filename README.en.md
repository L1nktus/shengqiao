# 声桥 — Shengqiao

> [!WARNING]
> **Turning on Bluetooth reception temporarily disables normal macOS Bluetooth functions.**
>
> Shengqiao takes exclusive control of the built-in Bluetooth controller. Bluetooth keyboards, mice, trackpads and headphones (including AirPods) connected through it will disconnect and cannot reconnect during reception. **Have a wired keyboard and mouse ready, or use the built-in MacBook keyboard and trackpad.**
>
> Turn off Bluetooth reception or choose “退出并恢复蓝牙” to let Shengqiao restore system Bluetooth. Windows LAN reception alone leaves Bluetooth available.

**Nintendo Switch 2** — The maintainer tested version 2.0.14 with a Switch 2 and confirmed that it connected and played audio normally.

**2.0.15** LAN playback can follow the Mac’s default media output or stay pinned to a device. New installations follow the Mac. Upgrades keep saved choices. Only the Mac needs updating.

**2.0.14** Check media boundaries and ignore stale volume controls. Remembered non-bonding devices can reconnect. When new pairing is disabled, a bonded device needs its existing key. Temporarily allow pairing if a device needs to pair again. Optional Windows update for multi-interface discovery.

**2.0.13** Includes [@lxhtt’s contribution #1](https://github.com/L1nktus/shengqiao/pull/1) for AVRCP-first volume control and custom Bluetooth names. The Mac menu no longer attenuates Windows audio. Lower system volume before playback if you previously muted or reduced this slider. The Windows sender stays at 2.0.12a.

**2.0.12a** On an already paired PC, exit the tray app and run Shengqiao-Update-2.0.12a.exe from the standalone update. Pairing and login settings are preserved. The sender folds side and rear channels into stereo for both speakers and headphones. Updating only the Mac cannot recover channels discarded by an older sender.

**2.0.12** A damaged Bluetooth trust list now triggers a warning. New pairing stays under your control. With reception off, use 蓝牙设置 → 管理已记住的设备 to reset damaged files after confirmation. If shutdown times out, the menu stops waiting and asks you to check system Bluetooth. Mac update only.

**2.0.11** Protect the app from broken or stalled Bluetooth control pipes. With Bluetooth reception off, open 蓝牙设置 → 管理已记住的设备 to forget one or all devices. The trusted count is consistent. LAN settings offer a permission repair for an otherwise valid local Windows pairing file. Mac update only.

**2.0.10** Bluetooth and LAN switches now occupy the first two rows of the Mac menu. Click anywhere on a row to toggle it. Fixed stale LAN playback status after a receiver exit and stale volume when a Bluetooth connection ID is reused. Mac update only.

**2.0.9** Keep more late Bluetooth audio during repeated stalls. Improve slow output starts, short packet losses and recurring LAN pauses. Mac update only. [Tests and trade-offs (Chinese)](docs/technical-notes.md)

**2.0.8** At 48 kHz, Bluetooth can bridge short gaps and temporarily buffer more audio after repeated stalls. LAN retains recent burst information during recovery. Mac update only. [Tests and latency trade-offs (Chinese)](docs/technical-notes.md)

**2.0.7** The Mac predicts sustained periodic audio during LAN gaps and keeps extra headroom for changing content. No Windows update is needed. [Simulation results and limitations (Chinese)](docs/technical-notes.md)

**2.0.6** The Mac keeps extra headroom after intermittent LAN stalls and can bridge up to 48 ms of stable audio. No Windows update is needed. [Simulation results (Chinese)](docs/technical-notes.md)

**2.0.5** The Mac retains extra LAN playback headroom for longer after an isolated large delivery gap. Bluetooth is unchanged. No Windows update is required. [Simulation results (Chinese)](docs/technical-notes.md)

**2.0.4** Bluetooth playback keeps its 32 ms startup threshold and allows up to 2 ms of additional headroom at moderate jitter. LAN behavior is unchanged from 2.0.3. No Windows update is needed. [Results (Chinese)](docs/technical-notes.md)

**2.0.3** Bluetooth controls now appear above Windows. LAN playback adapts to repeated bursts and allows reordered packets to catch up when enough audio remains. Bluetooth keeps its 32 ms startup threshold and softens abrupt gaps. Only the Mac needs updating. [Tests and trade-offs (Chinese)](docs/technical-notes.md)

**2.0.2** LAN playback now smooths brief gaps and raises the buffer during bursts of jitter. It eases back down when delivery stabilizes. Hover over the LAN status to see stalls and concealment time. Only the Mac needs updating. [Test results and limits (Chinese)](docs/technical-notes.md)

**2.0.1** The filled menu icon is reserved for Bluetooth reception. LAN playback opens the audio output on sound and releases it after three seconds of digital silence. Larger callbacks above 480 frames start sooner in synthetic tests. The Windows executable remains unchanged.

**2.0.0** Play Windows LAN audio and one Bluetooth source at the same time. Each path has its own volume, output and on/off control.

**1.1.5** Startup still uses 32 ms. With 120-frame output the mixer adapts to fluctuations in buffered audio and gradually corrects clock drift. The 480-frame fallback retains the previous controller.

**1.1.4** Improved resampling precision. When the queue runs low, the mixer checks for new audio every 2.5 ms with 120-frame output. The startup target remains 32 ms.

**1.1.3** The default buffer target and lower limit are now 32 ms.

**1.1.2** records local arrival timing and compares buffers offline after a confirmed stop. No audio is saved.

**1.1.1** keeps the 480-frame render cadence and submits 120-frame output slices. Failed opens or starts retry at 480 frames. See the technical notes for limitations.

**1.1.0** uses a preallocated audio queue. Stable playback reduces excess buffering gradually. Run `./verify.sh` after building to test with simulated devices only.

[简体中文](README.md) | **English**

Use a Mac as a Bluetooth audio receiver and play audio from Nintendo Switch / Switch 2 and other Bluetooth audio sources through the Mac's speakers.

The project started with a simple need: a docked Switch 2 was connected to a monitor without speakers, and the user wanted to hear game audio through a Mac. The current version is **2.0.15**, with single-source Bluetooth playback and automatic takeover by a newly connected device.

## AI-assisted development and maintenance

The account owner defines the requirements and primarily uses AI (Codex) to help write, modify, test, and maintain this project. **The account owner has no programming knowledge and cannot independently review the entire implementation.** The source is published to preserve the work, share practical experience, and help other developers and AI tools improve it.

This is a personal-use project. Professional human auditing, ongoing maintenance, and compatibility with every device are not guaranteed. Documentation distinguishes automated tests, simulations, and real-device experience. Issues and pull requests are welcome. Viewing, downloading, or forking this public repository does not grant write access; proposed changes are merged at the maintainer's discretion.

## Before using it

**Experimental software developed and used on macOS 27 with an M4 MacBook Pro, relying on private macOS Skywalk Bluetooth interfaces.** Actual validation is limited to that environment. Compatibility with other macOS versions, chips, and future updates is unconfirmed.

While receiving Bluetooth audio, the supervisor temporarily takes over the Mac's built-in Bluetooth controller. System Bluetooth is unavailable during reception. It attempts to restore the previous state when reception stops. **This is not an ordinary player that leaves system Bluetooth unaffected.** The project does not change SIP, install kernel patches, or unload system Bluetooth services. Building and synthetic tests do not take over Bluetooth; real reception requires macOS Bluetooth permission.

Dependencies include BTstack under personal/noncommercial terms. See the license section below: the entire repository must not be treated as uniformly MIT-licensed or unrestricted for commercial use.

## Features

- A menu bar control for receiving SBC / A2DP audio. By default, system Bluetooth is restored 20 seconds after the last audio source disconnects. This option can be turned off in the menu.
- Single-source Bluetooth playback: a newly connected device replaces the previous audio source without requiring a manual disconnect on the Mac.
- Volume, mute, device aliases, and an “Allow new device pairing” option. When new pairing is disabled, saved keys are protected and remembered non-bonding devices can still reconnect.
- Source-side AVRCP volume adjusts the received PCM without changing the Mac system volume, using absolute volume or volume-up/down commands.
- With reception off, use the “蓝牙名称…” menu item to save the Bluetooth name advertised at the next start.
- Local control commands for an existing SSH / iOS Shortcuts setup. The app does not enable SSH or configure credentials automatically.

Normal app launch starts with Bluetooth reception off. The controller is taken over only after the user explicitly enables reception. The Mac must remain awake. Publishing this source does not change reception or system settings on the original machine.

The Bluetooth name accepts up to 64 UTF-8 bytes, including Chinese text. Leaving it empty restores `Mac Switch Speaker`. Unlike a local device alias, this changes the advertised receiver name. Windows and other sources may cache the old name until the pairing is removed and recreated.

Hover over the Bluetooth volume label to see the control connection and volume. Source volume, the Bluetooth slider and macOS volume all affect playback. Device behavior still requires hardware validation.

## Windows audio

Use a trusted private IPv4 LAN with broadcast discovery and UDP 48572. On the Mac, choose 局域网设置 → 导出 Windows 配对包… to export a private pairing ZIP. This enables LAN reception, which remembers its setting. Allow local network access. Optionally enable 登录时启动声桥 under 局域网设置. Transfer the kit privately to your own Windows 10/11 x64 PC, extract all files, run Shengqiao.exe and confirm per-user installation and login startup. Delete the private ZIP and extracted files on both computers. Revoke the pairing on the Mac if the key leaks.

The sender reconnects automatically and forwards the default playback mix including calls and notifications. It leaves local playback unchanged and does not open a microphone. Pause from the tray for private calls. Automatic LAN output follows macOS. A pinned output waits for reconnection if unavailable. Bluetooth uses the built-in speakers. System Bluetooth headphones are unavailable during Bluetooth reception. The Windows build is unsigned. Synthetic tests and local interoperability checks do not establish native Windows capture, latency or real device compatibility.

## Build

The actual development and use environment is **macOS 27 on Apple Silicon (M4)**. Building also requires Xcode Command Line Tools, CMake 3.20+, Python 3 and Go 1.25+. The repository includes a pinned BTstack source subset and a prebuilt arm64 PortAudio 19.7.0 library. That library is a dependency, not pairing data or a personal runtime file.

The `14.0` values in the build scripts and app metadata are configured minimum deployment targets, not the development OS version or a verified minimum runtime version. The bundled PortAudio library separately declares a minimum OS version of `26.0`; this does not establish that the complete app works on macOS 26. **The documented real-world use is on macOS 27. Compatibility with macOS 14–26 has not been verified.**

```sh
python3 build_app.py --output build/声桥.app
```

Building creates the app without installing it or taking over Bluetooth. When ready to install, quit the old app, copy the new app to Applications, and open it. To use your own PortAudio build, pass `--portaudio-root` pointing to its headers and library directory.

## Tests and validation scope

```sh
./build/mixer-test
./build/receiver-policy-test
./build/receiver-control-test
python3 pairing_test.py ./build
python3 supervisor_test.py ./build/session-supervisor
```

These tests use fake transports, temporary pairing data, or simulated helpers; they do not open real Bluetooth hardware. Additional local-control tests are documented in the [technical notes](docs/technical-notes.md).

The user previously confirmed actual Switch 2 connection and audio playback, as well as playback from a Windows device. They also reported normal operation after updating the original Mac's OS. Simulations alone do not establish full real-device validation of automatic source takeover, NS2 reconnection with new pairing disabled, or compatibility across Macs. No guaranteed end-to-end latency or comprehensive device coverage has been established.

## Remote control

Through an existing SSH connection as the same logged-in Mac user, run:

```sh
"/Applications/声桥.app/Contents/MacOS/btmixctl" status
"/Applications/声桥.app/Contents/MacOS/btmixctl" toggle
```

These controls affect Bluetooth only. The client also supports `on` and `off`. Credentials remain in the user's own SSH / Shortcuts configuration and must not be committed. The control interface uses a same-user Unix socket; it does not add a TCP listener.

## Licenses and upstream sources

Original project code is covered by [MIT](LICENSE). **Third-party code and derived files retain their original license terms:**

- [BTstack](https://github.com/bluekitchen/btstack), pinned to commit `51e11ce3692abfe31b4ee3d66cffdeb1ae1626f2`: the [included license](BTSTACK-LICENSE.txt) restricts use to personal, noncommercial purposes; commercial use requires separate licensing arrangements.
- [PortAudio](https://www.portaudio.com/) 19.7.0: [copyright and license](PORTAUDIO-LICENSE.txt). An arm64 dynamic library is currently included.
- LAN components include the Go runtime and standard library. See [Go license](GO-LICENSE.txt).
- SBC codecs and related components: [notices](SBC-NOTICES.txt), [Apache 2.0 text](APACHE-2.0.txt), and the original source-file headers.
- Pinned dependency versions are listed in [vendor/versions.json](vendor/versions.json). Other third-party notices remain in their source files. See also [license scope (Chinese)](LICENSES.md).

The repository and source packages exclude real pairing keys, device trust lists, personal aliases, logs, audio recordings, and private shortcuts. Please read the [contribution guidelines (Chinese)](CONTRIBUTING.md) before reporting issues. The [maintenance policy (Chinese)](MAINTENANCE.md) explains how the project is maintained with AI assistance at the account owner's request.
