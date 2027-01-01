# 声桥

**简体中文** | [English](README.en.md)

把 Mac 用作蓝牙音频接收端，让 Nintendo Switch / Switch 2 等蓝牙音源通过 Mac 的扬声器播放声音。

项目起因：Switch 2 接到底座后，所用显示器没有喇叭，希望直接使用 Mac 播放游戏声音。当前版本 **1.0.7**，采用单音源接收、新设备自动接管的方式。

## AI 开发与维护说明

本项目由账号持有人提出需求，主要使用 AI（Codex）协助编写、修改、测试和维护。**账号持有人不具备编程知识，无法独立审查全部实现。** 公开源码是为了保存成果、分享实际使用经验，并方便其他开发者与 AI 继续改进。

这是个人使用项目，不承诺专业人工审计、持续维护或所有设备兼容。文档区分自动测试、模拟验证和真实设备体验；欢迎通过 Issues 报告问题，通过 Pull Requests 提交改进建议。公开查看、下载或 Fork 不授予本仓库写入权限，修改建议需由维护方决定是否合并。

## 使用前了解

**实验性项目，在 macOS 27、M4 MacBook Pro 环境下实现和使用，依赖 macOS 私有 Skywalk 蓝牙接口。** 目前实际验证范围以这套环境为准，其他系统版本、芯片和未来更新的兼容性尚未确认。

接收期间由监督程序暂时接管 Mac 内置蓝牙控制器，可能影响蓝牙耳机、鼠标、键盘等系统蓝牙设备；停止接收后尝试恢复原状态。**不能同时把它当作完全不影响系统蓝牙的普通播放器。** 不修改 SIP、不安装内核补丁、不卸载系统蓝牙服务。编译和模拟测试不需要接管蓝牙，首次真实接收需要 macOS 蓝牙授权。

依赖中包含 BTstack 的非商用许可，详见下方“许可”；不要将整个仓库理解为统一 MIT 或无限制商用的项目。

## 当前功能

- 菜单栏开关音频接收，播放 SBC / A2DP 音频。
- 单音源播放：新设备连接自动替换旧音源，无需先在 Mac 手动断开。
- 音量、静音、设备备注，以及“允许新设备配对”开关；已信任设备可在关闭新配对时重认证。
- 设备端通过 AVRCP 调节这路音频的音量，无需同步修改 Mac 系统音量；支持绝对音量及音量加减指令。
- 关闭接收后可在菜单的“蓝牙名称…”中设置其他设备搜索到的名称，保存后下次开启接收时生效。
- 本机控制命令可供已有 SSH / iOS 快捷指令使用；不自动开启 SSH 或配置凭据。

正常启动 App 默认不接收，用户明确开启后才接管控制器。主机需保持唤醒；本次发布不修改现有电脑上的接收或系统设置。

蓝牙名称支持中文，最多 64 个 UTF-8 字节（中文通常每字 3 字节），留空恢复 `Mac Switch Speaker`。这是对外广播的名称，与“设备备注”不同；Windows 等设备可能缓存旧名称，需要删除旧配对并重新搜索。

设备端音量、声桥内的音源/总音量、Mac 系统音量都会影响最终响度。排查时可固定 Mac 系统音量，先将声桥内音源音量和总音量设为 100%、增益设为 100%，再在 Windows 等音源端调节。鼠标悬停音源名称可查看音量控制通道是否连接，以及最近收到的设备端音量。不同设备/驱动的实际指令行为仍需实机验证。

## 构建

实际开发和使用环境为 **macOS 27、Apple Silicon（M4）**；构建还需要 Xcode Command Line Tools、CMake 3.20+、Python 3。仓库包含固定版本 BTstack 源码子集与 arm64 PortAudio 19.7.0 预编译库（该库是依赖，不是配对数据或本机运行文件）。

源码中的 `14.0` 是构建脚本和 App 元数据里配置的最低部署目标，并非开发系统版本，也不是已验证的最低运行版本。附带 PortAudio 库另有 `26.0` 最低系统标记；这同样不能证明完整 App 兼容 macOS 26。**本项目目前只明确记录 macOS 27 实际使用，未验证 macOS 14–26 的兼容性。**

```sh
python3 build_app.py --output build/声桥.app
```

构建仅生成 App，不安装、不接管蓝牙。确认后退出旧版，将 App 复制到“应用程序”并打开。需要源码构建 PortAudio 时，可通过 `--portaudio-root` 指向自己的头文件及库目录。

## 测试与验证范围

```sh
./build/mixer-test
./build/receiver-policy-test
./build/receiver-control-test
python3 pairing_test.py ./build
python3 supervisor_test.py ./build/session-supervisor
```

这些测试使用假传输、临时配对数据或模拟助手，不打开真实蓝牙。更多本机控制测试见 [技术说明](docs/technical-notes.md)。

使用者曾确认 Switch 2 实际连接和音频播放，以及另一台 Windows 设备的播放；原电脑更新系统后曾报告仍正常。新设备自动接管、关闭配对后的真实 NS2 重连及跨机器兼容不能仅凭模拟测试宣称全面通过。没有测得可保证的端到端延迟或最大设备覆盖范围。

## 远程控制

在已有同用户 SSH 连接中运行：

```sh
"/Applications/声桥.app/Contents/MacOS/btmixctl" status
"/Applications/声桥.app/Contents/MacOS/btmixctl" toggle
```

也支持 `on`、`off`。凭据由使用者自己的 SSH / 快捷指令管理，不放入仓库。控制接口为同用户 Unix socket，不新增 TCP 服务。

## 许可与来源

本项目新增的自有代码采用 [MIT](LICENSE)，**第三方代码及衍生文件仍遵循原许可**：

- [BTstack](https://github.com/bluekitchen/btstack)：固定提交 `51e11ce3692abfe31b4ee3d66cffdeb1ae1626f2`，[随附许可](BTSTACK-LICENSE.txt) 限定个人、非商用目的，商用需另行处理授权；sdp_server_trace.c 衍生自该版本。
- [PortAudio](https://www.portaudio.com/) 19.7.0：[版权与许可](PORTAUDIO-LICENSE.txt)，当前附带 arm64 动态库。
- SBC 编解码器及相关组件：[通知](SBC-NOTICES.txt)、[Apache 2.0 文本](APACHE-2.0.txt)，以及各源文件原有头部。
- 依赖固定版本见 [vendor/versions.json](vendor/versions.json)，其他第三方许可保留在源文件中。

分享包和仓库不包含真实配对密钥、设备信任名单、个人备注、日志、录音或私人快捷指令。问题反馈请先阅读 [参与说明](CONTRIBUTING.md)。
