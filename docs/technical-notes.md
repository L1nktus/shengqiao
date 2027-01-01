# 声桥 2.0.15 · 2027-01-01 · 局域网输出

未设置 lan.output 时采用 kAudioHardwarePropertyDefaultOutputDevice（媒体输出）。保存 UID 则锁定该设备，离线不回退。监听设备列表与默认输出，启动助手后先注册再读取并随首条配置发送，注销时对称清理。注册失败时利用助手状态更新重新读取。沿用原助手切换设备的关闭与重开流程，切换可能短暂停顿。自动模式可能随系统回到外放。未更改系统输出、静音、蓝牙接收路径或网络协议。

构建、verify.sh 和打包验签通过。模拟同列表切换、默认设备暂缺、锁定和恢复自动。测试环境未读到可供比对的默认输出，耳机热切换及实际播放待实测。回退 2.0.14。

# 声桥 2.0.14 · 2027-01-01 · 本机候选版

以 2.0.13 为基线。校验音频包中的扩展长度、尾部填充和分片容量，遇到无效数据清掉未完成的分片，后续完整帧可以继续解码。保留原来的解码、混音、起播、断流补音策略和蓝牙控制器恢复流程。先准备音频端点，再宣布新连接为当前音源。忽略旧设备的迟到音量命令，淘汰不属于当前设备或已被替代的音量控制通道。

新配对关闭时，已有长期密钥可读，禁止自动改写和删除。对要求重新配对的已绑定设备拒绝自动确认，菜单提示临时开启配对。保留仅按地址记住的设备的重连路径，避免强制无绑定音源每次重新配对。地址本身不证明身份，接管仍在连接请求时触发，不能保证同地址的尝试完全不会打断现有播放。未改变单音源、新设备接管及陌生地址拒绝策略。升级不迁移配对记录。

改用固定版本 BTstack 自带的 SDP 源文件，去除重复副本和常规报文打印，保留错误与恢复状态。日志使用目录描述符和追加写，拒绝链接和非普通文件，用原子重命名轮换。控制路径超长时给出明确提示，菜单仍可用。Windows 托盘和升级提示共用版本常量，重复广播目标只发送一次，连接超时后先用上次确认的地址尝试两秒，再广播。Mac 地址变化时可能多等两秒，未放宽来源检查，不保证所有跨网段路由可用。Windows 仍未数字签名，独立更新文件请保留原名。

本机构建和完整 verify.sh 通过。临时配对库验证无绑定重连、有密钥重配拒绝、保护持久化记录、显式允许重配、陌生设备不接管。receiver-control-test 验证正常帧、扩展与填充、截断、分片、恢复和旧控制释放。另用 Clang 地址与未定义行为检测运行控制和存储测试。七组菜单模拟覆盖日志链接和轮换，控制客户端测试超长路径。局域网发现、认证、降混和格式测试另跑 go test -race。未启动真实蓝牙接收，NS2 真机重连、实际音质和 Windows 多网卡恢复待验证。回退基线 2.0.13。

# 声桥 2.0.13 · 2027-01-01

基于 2.0.12a 整合 [lxhtt 的 PR #1](https://github.com/L1nktus/shengqiao/pull/1)。保留当前单音源接管、配对开关、独立局域网接收、原有的补音统计。控制与音频通道按设备地址关联，先到的音量只应用于同一设备。最后一条通道释放时清理，悬停蓝牙音量标签查看控制状态。

蓝牙名称在关闭接收时修改，下一次启动由菜单经监督进程传入。名称限制为 1 至 64 个 UTF-8 字节。拦截 BTstack 会展开为本机蓝牙地址的全零地址占位符，启动日志过滤广播名称。用真实协议栈和模拟传输测试最长名称。服务记录缓冲留出额外空间。

Mac 菜单移除 Windows 音量滑块，向接收助手固定传入 100，不再读取旧的 lan.volume。保留旧偏好供回退使用。Windows 发送端与 2.0.12a 相同。

音量回归测试在 2.0.12a 的 receiver.c 上因先到的控制通道未登记而失败。整合后，模拟两种顺序、静音、按键、重连、其他设备及失效控制编号，检查实际 PCM 振幅。receiver-control-test 另用 AddressSanitizer 和 UndefinedBehaviorSanitizer 运行通过。未启动真实蓝牙接收，未验证真机音量按键、改名缓存和断线重连。

# 声桥 2.0.12a · 2027-01-01

在本地 2.0.12 候选版上更新 Windows 发送端。旧版只使用前三路。新版按 WAVEFORMATEXTENSIBLE 的 dwChannelMask 从低位到高位分配声道。缺失或位数不符时按常见布局推断，非标准顺序可能定位有误。前左右原幅，中置向两边、侧后向同侧各乘 1/√2，低频效果向两边各乘 0.25，后中及未知位置各乘 0.5。单声道及双声道沿用旧路径。多声道重采样后左右联动限峰，即时衰减，恢复时间常数约 100 毫秒。可能短暂压低响度，无法保留独立前后定位。传输仍为每包 5 毫秒、48 kHz、16 位立体声。

Shengqiao-Update- 前缀的独立更新程序只替换已配对电脑的发送程序，先检查现有用户能读取原配对，保留自启偏好，忽略旁边的配对文件。常规导出包继续使用 Shengqiao.exe。两者是同一二进制。独立更新 ZIP 附 Windows.txt、LICENSE、GO-LICENSE.txt，无私人配对。

使用项目内 GOCACHE 构建。完整 verify.sh 通过。lan 目录 go test -count=1 -run TestDownmix 检查逐声道合成信号、异常掩码、限峰及 16/24/32 位 44.1/48/96 kHz。Windows x64 交叉编译、双平台 vet 通过。额外 lan_cross_test.py 无法初始化临时 CrossOver 环境，wineserver 的 Mach 端口注册失败。真实 Windows 采集、安装、自启和耳机切换未测。

# 声桥 2.0.12 · 2027-01-01 · 本机构建

## 蓝牙异常恢复

- 2.0.11 的 trust_error 发出 error，菜单随即停止接收。现改发 trust_warning，菜单提示并维持配对开关。信任表不可用时仍拒绝把设备判为可信，需用户自行允许新配对才可接纳。密钥库异常仍停止接收。
- 旧版管理窗口遇到格式错误直接返回。现只允许清空文件名严格匹配、属于当前用户、单链接、可打开的普通文件，且长度、记录宽度或文件头错误。逐文件清空会丢失该文件中的全部记录，保留正常文件和偏好。有效密钥下次可重建对应信任。确认时重新取得会话锁，复核损坏文件集合、文件号、长度和状态变化时间。权限问题、链接和读取错误不按损坏处理。多文件删除期间磁盘异常可能只完成一部分。格式正确的内容错误无法识别。
- 原有守护进程能处理接收引擎失联，但菜单无限等待监督进程退出和输出 EOF。现保留 24 秒无输出检测，每 2 秒检查一次。进入停止后另计 25 秒，覆盖查询、切换、引擎退出、恢复和重试的正常预算。超时仅向本次仍运行的监督进程发送 SIGKILL，独立守护进程继续按租约和会话锁恢复。再等最多 2 秒，释放菜单、应答退出，取消旧读取并隔离迟到事件。守护进程仍持锁时重开可能需稍等。超时不视为成功恢复。
- 复测命令为 `python3 build_app.py --output build/声桥.app` 和 `./verify.sh`。menu_session_test.py 将停止和最后等待缩为 0.45 和 0.15 秒，模拟沉默、拒绝退出、退出请求、管道被继承、正常停止及回执异常。使用临时数据检查取消、确认、确认期间文件变化、无关文件、链接和 Windows 隔离。未实测真实控制器恢复、真实删除或重配。构建器提示本机 PortAudio 库面向 macOS 26，未确认较老系统兼容性。可回退 v2.0.11，回退程序无法找回已清空的记录。

# 声桥 2.0.11 · 2027-01-01

## 蓝牙控制和设备管理

- 启动蓝牙助手前设置 F_SETNOSIGPIPE 和 O_NONBLOCK。写入短指令失败时关闭管道，后台按输入结束走停止和系统恢复流程。满管道时宁可停止蓝牙接收，也避免卡住菜单或悄悄忽略配对策略更新。独立的局域网助手继续工作。
- 菜单只采纳 sources 中的信任数量，忽略旧 pairings 事件的密钥数量。成功配对但没有可复用密钥的设备也计入。
- 只有蓝牙接收关闭后才能管理已记住的设备。DeviceRecords.swift 按 pair_store.c 的两种文件格式读取所有本机控制器记录，按设备地址去重。确认后重新检查列表并获取同一把会话锁。先暂存所有改动，再逐文件原子替换。中途磁盘故障可能只有部分文件写入，界面会提示重新核对。忘记设备同时移除本机备注和音量，保留其他设备及 Windows 配对。新配对开关维持原设置。
- 迁移后本机 Windows 配对文件权限异常时可手动修复。只允许当前用户拥有的可读、单链接、32 字节普通文件。通过同一描述符校验和修改，不更换密钥。长度检查无法确认密钥内容正确。快捷指令示例不再写死旧版本。
- menu_session_test.py 用模拟管道和临时记录覆盖断管、写满、信任计数、取消及确认删除。LANControlTests.swift 检查锁冲突、记录变更、损坏、链接、权限修复与跨通道隔离。未在真实设备上测试删除或修复。

# 声桥 2.0.10 · 2027-01-01

## 接收开关和菜单

「蓝牙接收」「局域网接收」固定在主菜单前两行。每行显示状态，可以点开关、点整行，或用方向键选中后按回车或空格。音量保留在主菜单，蓝牙音量只在有音源时显示。配对、备注、自动关闭和刷新缓冲移到「蓝牙设置」，输出设备、登录启动和 Windows 配对移到「局域网设置」。只有蓝牙接收就绪才显示实心菜单栏图标。

在同一台 Mac 上用模拟状态读取 AppKit 菜单尺寸。与 2.0.9 相比，未连接蓝牙音源时高度从 598 点降至 315 点，连接时从 659 点降至 371 点。主菜单打开时不再枚举音频设备，展开「局域网设置」时再读取列表。接收启动和输出设备变化时仍会检查路由。

## 状态与验证

- 局域网接收进程退出或控制写入失败时，立即清空统计并显示重试状态。原有重启间隔保持不变。
- 蓝牙连接编号复用时，按设备重新加载备注和音量。旧滑块的回调不会再写入新连接。
- 临时目录中的模拟接收进程覆盖两路独立开关、异常退出、连接编号复用和菜单状态。另用模拟菜单检查浅色和深色布局、鼠标点击和键盘操作。未启动真实蓝牙接收。
- 本机构建的蓝牙引擎、局域网接收程序及 Windows 发送程序均与已安装的 2.0.9 逐字节一致。没有调整音频参数。

# 声桥 2.0.9 · 2026-12-26

## 蓝牙和混音

48 kHz 蓝牙的恢复目标达到 77 毫秒时，允许积压到 200 毫秒才裁剪。首次起播仍为 32 毫秒。沿用 2.0.8 的 90 组严重干扰测试，耗尽 667 → 648 次，累计空白 19041 → 15007 毫秒，裁剪 6624 → 2269 毫秒。平均排队 105.53 → 109.18 毫秒。相应调整 bluetooth_burst_test.c 的四项限制，允许严重干扰下平均排队小于 111 毫秒，收紧空白、裁剪和耗尽上限。

Apple Silicon 的 Clang 构建对重采样内循环启用向量化。resampler_test.c 与串行计算比较，本机 200 万个合成采样最大差约 3.64 × 10⁻¹¹，取整后全部一致。混音耗时改善不能直接换算成整机省电或端到端延迟。

## Windows 局域网

- 输出启动耗时达到 160 毫秒时，把该次连续静音释放时间从 3 秒延长至 16 秒，代价是设备多工作至多 13 秒。静音超过 3 秒后再响先清掉旧数据。断开、换设备和普通启动沿用原策略。
- 首次播放前若积压超过 160 毫秒，优先舍弃多余的全零尾包。必须裁剪时，在首次环形队列回绕前保留开头 10 毫秒，再用 2 毫秒过渡到较新的声音。中间内容仍会丢失。lan_onset_test.c 在 205 至 650 毫秒的五种积压量下均保留了 2 毫秒首音标记。另测了 165 至 200 毫秒通知的静音尾、清空和回绕。
- 原包与冗余修复优先。在原有乱序时限内仍无法修复的 1 至 3 包缺口，尝试从最近 40 毫秒连续原始数据中找到同时吻合两侧波形的片段。逐声道检查能量、峰值和跳变，无法可靠匹配就补静音。合成数据不参与冗余修复，不延长等待。Lost 统计未获得真实数据的包，Patched 是其中用波形补齐的数量。与播放队列耗尽时的 ConcealedMs 分开计数。
- 处于恢复期、最近一次耗尽缺少稳定周期且再次观测到至少 80 毫秒的交付间隔时，保留约 90 秒的 96 毫秒缓冲目标，仍受上限约束。lan_burst_test.c 的 4 相位、每轮 180 秒测试在第 27 和 117 秒加入两次迟到。扫频累计未覆盖 147.94 → 93.85 毫秒，噪声 467.94 → 260.58 毫秒，平均排队 86.30 → 90.26 毫秒。512 帧稳定网络模拟排队仍为 18.07 毫秒。

以上为离线模拟。补音可能产生短暂的重复或音色变化。未测真实设备听感及声学端到端延迟。Windows 发送程序和传输协议无需更新。

# 声桥 2.0.8 · 2026-12-25

## 蓝牙成批迟到

保持 32 毫秒起播。48 kHz、120 帧回调在真实样本耗尽时检查最近 10 毫秒的变化和能量。通过检查后复用局域网的双声道预测，只填本来会空白的部分，最长 42 毫秒。真实声音就绪时交叉淡入。直流、孤立脉冲和低相关的短衰减分支沿用原有淡出。补音可能听起来像延音，尤其在曲调突然改变或信号突然中断时。44.1 kHz 和 480 帧回调不启用这套补音。

持续严重抖动时，原先达到 90 毫秒目标后再耗尽，迟到数据集中回来又可能冲过 160 毫秒，一次丢掉约 70 毫秒。在上述快速路径中，达到 90 毫秒后再耗尽才允许目标升到最多 120 毫秒。目标超过 90 毫秒期间，裁剪线暂时放宽到 200 毫秒，稳定后逐步回落。极端环境下延迟可能更高，仍有可能耗尽或裁剪。暂停与清空回到起播目标。

蓝牙日志的 underruns 仍统计真实输入耗尽。新增 concealedMs 与 unfilledMs 记录短回调中合成过渡和剩余空白的累计毫秒，每次中断只统计前 250 毫秒。合成片段包含淡出，空白也可能是原音源的正常结束。两项都不能直接换算成听到的断音次数。

## 对照与取舍

bluetooth_burst_test.c 在 48 kHz 下测试 480、960、1024 帧三种批次、六种延迟、五个起播相位，各 40 秒。每 7 秒内连续三次把数据延后 90 到 165 毫秒再按序补齐。使用恒定信号排除预测影响。用同一测试对照 2.0.7 和 2.0.8，旧版编译时加 -DCOMPARE_ONLY。排队是每轮首秒之后未读输入的均值，其他项为 90 轮合计。

| 版本 | 排队 ms | 耗尽次数 | 起播后空白 ms | 裁掉输入 ms |
| --- | ---: | ---: | ---: | ---: |
| 2.0.7 | 89.88 | 955 | 38290.31 | 27800.83 |
| 2.0.8 | 105.53 | 667 | 19041.31 | 6624.35 |

连续四次耗尽后恢复稳定的单测中，目标先升至 120 毫秒，恢复供数后第 129 秒降回 32 毫秒，末次未读输入为 18.75 毫秒。期间没有新增耗尽或丢帧。

quality_test.c 另测预测时长上限、重新衔接、环形队列回绕、静音声道、暂停、刷新及采样率切换。以上均为模拟，不能推断真实设备断音率或端到端延迟。

## 局域网

非静音且无法使用长周期预测的输入耗尽时，保留此前的峰值与保护剩余时间，清掉不完整的采样窗口和旧调速指令，跳过重新预热。静音、刷新、换设备仍清除旧状态。Windows 端和网络协议不变。

lan_burst_test.c 新增双声道噪声、512 帧回调、四个起始相位的成批迟到模拟，噪声仍只允许短淡出。2.0.7 到 2.0.8，耗尽 15 → 14 次，未覆盖 261.77 → 252.29 毫秒，平均排队 95.70 → 95.79 毫秒。对部分稀疏停顿，仍会在第一次迟到时断音。

# 声桥 2.0.7 · 2026-12-23

## 按声音内容处理局域网停顿

真实声音耗尽时，检查最近约 151 毫秒内是否有稳定的双声道共同周期。通过粗略搜索和跨四个周期的细化估计得到四分之一采样点精度的周期长度。逐声道验证相关性和能量，排除明显衰减和直流信号。对齐四段波形后取平均，平滑残余噪声，按声道限幅。预测最初维持 32 毫秒，再逐渐淡出，总长上限 100 毫秒。真数据恢复时仍用短交叉淡入衔接。证据不足时保留 2.0.6 的短过渡。清空、静音和切换设备仍隔离旧声音。

在额外保护期间，用当前真实音频判断能否预测。符合条件时取消延长至 20 或 56 秒的缓冲保护，平稳超过 16 个观察窗口时允许日常目标提早回落。判定依赖最近的声音，无法预知下一次停顿时内容是否变化。首次起播、蓝牙、发送端与网络协议均不变。

## 同条件对照

使用同一份 lan_burst_test.c 测试三个版本。旧版加 -DCOMPARE_ONLY，沿用原来五组双声道持续音叠加独立噪声，新增音高持续变化的两组扫频。每组 4 个起播时刻，各 180 秒。平均排队为七组均值，其余为累计值。所有版本均无积压丢帧。

| 版本 | 平均排队 ms | 缓冲耗尽次数 | 合成过渡 ms | 仍空缺 ms | 近静音 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 2.0.4 | 75.39 | 117 | 1745.48 | 842.25 | 914 |
| 2.0.6 | 85.56 | 67 | 1311.73 | 174.89 | 209 |
| 2.0.7 | 79.71 | 95 | 2014.76 | 72.52 | 83 |

五组稳定音的平均排队分别为 76.65、64.91、45.02、87.42、104.75 毫秒（间隔 12 秒、间隔 53 秒、轻微、混合、密集）。累计近静音均为零。两组扫频分别为 88.36 和 90.84 毫秒，间隔 53 秒的扫频仍有 83 毫秒近静音。两组扫频的耗尽及排队与 2.0.6 相同。稳定网络单测起播 25.33 毫秒，排队 18.07 毫秒。

对稳定音改用更严格的空缺时间与排队约束，同时按 2.0.4 限制耗尽次数。原先 2.0.6 对稀疏和周期性迟到的较低耗尽次数要求保留在扫频测试。2.0.7 在可预测内容上允许比 2.0.6 更多次用合成声音过渡，可能听到延音、节奏改变或音色差异。

lan_prediction_test.c 另测 11 个基频、每个 12 种起始相位，使用带噪声的三谐波历史，预测后续 60 毫秒。以不含随机噪声的理想持续音为参照，累计误差平方和除以参照能量。归一化均方误差依次为 0.654533、0.478227、0.025592。另测了环形队列跨界、历史不足、单声道静音、另一声道为独立噪声、音量突降及预测时限。

这些数值衡量模拟中的空缺与合成波形误差。预测无法还原停顿期间新发生的声音。游戏音效、人声、实际网络和端到端声学延迟未实测，不能据此推算实际听感改善倍数。

# 声桥 2.0.6 · 2026-12-23

Windows 局域网在此前 7 个观察窗口没有明显下探、收包间隔达到 60 至不足 85 毫秒时，也保留至少 20 秒的额外缓冲目标。沿用 2.0.5 的 104 毫秒目标和防溢出上限。起播门槛不变。

持续且相邻采样相关的声音，在至少有 60 毫秒历史、最近 56 毫秒的能量变化和衔接相似度通过检查时，可取一段最多 48 毫秒的历史声音渐弱补音。匹配失败仍尝试原来的 32 毫秒片段。补音可能听到短暂重复或音色变化，不能恢复原始波形。

与已安装的 2.0.4 对照。每组 4 次，每次模拟 180 秒，512 帧输出。新增每 12 秒延迟一批的场景，设定间隔 68 至 98 毫秒。下表列出平均排队和累计值，两版均无积压丢帧。

| 场景 | 平均排队 ms | 耗尽次数 | 补音后仍空缺 ms |
| --- | ---: | ---: | ---: |
| 间隔 12 秒 | 77.07 → 88.36 | 19 → 5 | 29.85 → 0 |
| 间隔 53 秒 | 67.65 → 90.84 | 12 → 4 | 342.35 → 72.52 |
| 轻微波动 | 45.79 → 45.79 | 2 → 2 | 0 → 0 |
| 混合波动 | 87.78 → 89.74 | 24 → 18 | 4 → 0 |
| 密集严重波动 | 104.75 → 105.02 | 29 → 29 | 93.85 → 29.85 |

合成测试覆盖持续音与噪声，不代表真实听感。长停顿仍可能断音，保留余量时可能感到声画不同步。蓝牙和 Windows 发送端未改动。

# 声桥 2.0.5 · 2026-12-23

## Windows 局域网偶发断音

上一版在连续约 8 秒平稳后就开始降低额外缓冲。间隔几十秒的大幅波动再次出现时，队列可能已经太浅。这次在收包间隔达到 85 毫秒且此前 7 个观察窗口没有明显下探时，将额外缓冲目标维持在至少 104 毫秒约 56 秒，仍受防溢出上限约束。随后按原有策略回落。通过微调播放速度逐步积累余量，首次起播门槛、Windows 发送程序和蓝牙保持不变。清空时重置这段记忆。

沿用 2.0.3 的局域网模拟方法，新增第 27、80、133 秒分别出现约 95、98、99 毫秒交付间隔的场景。每组 4 次，每次 180 秒。以下为平均排队及累计耗尽次数、累计未能补音时长。两版均无积压丢帧。

| 场景 | 排队 2.0.4 → 2.0.5 | 耗尽次数 | 未补音 |
| --- | ---: | ---: | ---: |
| 间隔 53 秒 | 67.65 → 90.84 ms | 12 → 4 | 342.35 → 136.52 ms |
| 轻微波动 | 45.79 → 45.79 ms | 2 → 2 | 0 → 0 ms |
| 混合波动 | 87.78 → 89.74 ms | 24 → 18 | 4 → 4 ms |
| 密集严重波动 | 104.75 → 105.02 ms | 29 → 29 | 93.85 → 93.85 ms |

初次突发停顿仍可能听见。排队增加会影响声音同步。以上为合成输入和模拟输出，不代表实机端到端延迟或真实断音率。

# 声桥 2.0.4 · 2026-12-21

## 蓝牙短时波动

有时队列在下一批数据抵达前刚好耗尽。即使只差几帧，随后重新起播也要再等一段。快速输出时，每秒观察播放队列的平均值与最低值之差。差值在 13 至 22 毫秒之间时，适当提高日常缓冲目标，增量最多 2 毫秒。这部分额外余量不把目标推过 32 毫秒。原有严重干扰保护、32 毫秒首次起播门槛、480 帧回退及局域网算法不变。设备已经稳定或严重受扰时不会固定添加 2 毫秒。代价是某些轻微抖动下会略微增加排队。

## 对照测试

- 用约 175 秒的同一段蓝牙到达节奏进行离线对照。以固定合成样本代替声音，起播相位从 0 至 9.75 毫秒，每 0.25 毫秒取一个。2.0.3 与 2.0.4 平均起播均为 44.88 毫秒，平均输入排队从 24.00 降到 22.77 毫秒。40 次回放合计耗尽从 24 次降到 0 次，累计静音从约 555 毫秒降到 0，均未丢帧。避免长时间重新起播后，这段数据的平均排队反而更短。同一记录的多次回放不能推算实际故障率。
- `pacing_test.c` 增加交替交付 896 和 1024 帧的合成测试。每个组合测八个起播相位，每次 70 秒。常规传输加入 0 至 3 毫秒扰动，每 43 批额外延后 6 毫秒，另有一次额外延后 14 或 16 毫秒。表中为平均输入排队与每组八次的累计值。两版都没有积压丢帧。

| 采样率和额外等待 | 排队 2.0.3 → 2.0.4 | 耗尽次数 | 累计静音 |
| --- | ---: | ---: | ---: |
| 48 kHz，14 ms | 24.30 → 24.49 ms | 2 → 0 | 48.17 → 0 ms |
| 44.1 kHz，14 ms | 24.02 → 24.47 ms | 2 → 0 | 57.85 → 0 ms |
| 48 kHz，16 ms | 25.99 → 24.90 ms | 6 → 1 | 148.44 → 22.96 ms |
| 44.1 kHz，16 ms | 25.49 → 25.18 ms | 6 → 2 | 174.48 → 53.50 ms |

模拟只覆盖接收端音频队列，不含实际设备的编码、传输和扬声器延迟。维持手动开关蓝牙、局域网单独常开和原有双路输出。

# 声桥 2.0.3 · 2026-12-21

## 菜单和诊断

蓝牙接收、已连接音源及独立音量、备注和配对设置在上方。Windows 局域网接收、音量、输出、导出与设置在下方。只有蓝牙接收就绪时显示实心图标。状态栏图标、提示和开关标记在内容不变时复用。菜单测试覆盖蓝牙连接前、双路播放、开关局域网以及蓝牙退出后的排列。

蓝牙的 `sources` 日志用 UTC 时间标记。连接或播放状态改变、输入欠载、丢帧或输出欠载计数改变时立即记一条。其他情况下有设备每 30 秒、无设备每 120 秒记录摘要。缓冲目标的微调不再单独触发写入。状态查询增加 `bluetoothMetrics`，两路指标都只取指定数字和布尔值，不含声音、地址、配对资料或备注。

局域网保留 2.0.2 的统计，另提供以下数据。

- `IngressTiming` 表示本次已启用系统接收时间戳。`IngressGapMs` 为本次报告周期内 Mac 内核收到相邻有效音频包的最大间隔，忽略前一包全零及超过一秒的间隔。`ReadWaitMs` 为同一周期中从系统接收至程序读取并验证音频包的最长时间。两者不一定发生在同一包，不能相减。时间戳不可用时播放继续，相关零值不能用于定位原因。
- `OpenMs` 为最近一次开启音频输出所用的毫秒数。设备冷启动造成的等待不再计入下一包的抖动学习。内核间隔可包含 Windows 调度与采集停顿，读取等待可包含 Mac 打开设备和本地调度耗时。
- `LongGaps` 统计前一包非全零、程序读取相隔超过 150 毫秒的次数。`Reordered` 统计等待期间原包赶到并填补队首空缺的次数。`TrimmedMs` 是积压超过 160 毫秒后主动裁掉的输入时长，不计显式清空。计数随接收助手重启清零。

## 局域网播放

- 分开计算日常缓冲和突发间隔所需的额外缓冲。日常目标最高 80 毫秒。观察到较大波动时，临时目标可达 123 毫秒，并按近期最高队列留出防溢出余量。用播放时钟逐步调整，不暂停等待。若连续八个观察窗口没有明显波动，额外目标每秒回落 2 毫秒。初次起播门槛与稳定网络策略不变。
- 收包顺序错乱时，正常包仍直接入队。已有至少 20 毫秒输入可播时，在保留 16 毫秒余量的前提下等待原包或修复包，最多 12 毫秒。同一批空缺共用一个截止时间。队列很浅时保留旧版短等待。窗口将满时先处理旧空缺，避免整批丢弃。没有改动 Windows 发包格式、配对或认证。
- 缓冲确实耗尽、声音有持续性却不适合短周期循环时，尝试使用近期一段左右声道对齐的声音做一次最长 32 毫秒的衰减过渡。要求能量稳定、起点匹配且相邻样本有关联。纯噪声仍限于 8 毫秒，周期明确时仍限于 42 毫秒。对各声道分开限幅。静音、清空和换设备时不带入旧声音。补音可能引入听感变化，无法恢复原始内容。

## 局域网对照

`./verify.sh` 增加 `lan_burst_test.c`。同一测试文件也可放入 2.0.2 源码根目录，加 `-DCOMPARE_ONLY` 编译。每个场景 4 个起播时刻，各模拟 180 秒，48 kHz 双声道，左 220 Hz、右 330 Hz，各混入独立噪声。每 10 毫秒两包，发送时钟间隔增加 100 ppm，加 0 至 3 毫秒的扰动。第 27 至 150 秒按固定序列延后交付，迟到的包集中补回，不主动丢包。每次输出 512 帧。排队按每次回调前后待播放帧数的均值估算，含已取出未提交的样本。去掉开头两秒，近静音判据同 2.0.2，表中耗尽次数和近静音时长为四次合计。

| 场景 | 平均排队 2.0.2 → 2.0.3 | 耗尽次数 | 近静音时间 |
| --- | ---: | ---: | ---: |
| 轻微，每 3 秒一次 | 49.93 → 45.79 ms | 2 → 2 | 0 → 0 ms |
| 混合，每 3.15 秒一次 | 73.01 → 87.78 ms | 54 → 24 | 202 → 7 ms |
| 密集，每 0.45 秒一次 | 96.72 → 104.75 ms | 194 → 29 | 301 → 103 ms |

三组均无积压裁剪。在原有 `lan_latency_test.c` 中，稳定网络平均起播 25.33 毫秒、平均排队 18.07 毫秒，均与 2.0.2 相同。普通抖动下平均排队从 24.43 变为 24.47 毫秒，未测到欠载。频繁长间隔会额外增加排队。测试衡量模拟波形的连续性，不代表真实游戏延迟或听感评分。

## 蓝牙断音边缘

保留 32 毫秒起播及原有等待和回退规则。120 帧快速输出真正断音时，对最后一小段仍在手中的有效声音最多淡出 48 帧，恢复时最多淡入 48 帧。不添加额外样本，已经提交给设备的声音不能回改。480 帧回退路径保持原样。另测了降低重新起播门槛的方案，部分送包节奏下反复耗尽，未采用。

`quality_test.c` 分别以 44.1 和 48 kHz 输入 34 或 36 毫秒的固定非零双声道信号，再人为停顿后恢复。四种组合在断点处的最大采样值跳变从 12000 降到 245，第一次静音与恢复的位置相同。这是专门检测突变的测试信号，不代表所有声音都能达到同样的降幅。

## 验证范围

模拟测试检查了乱序、修复包、同批空缺超时、静音边界和日志脱敏。本机 UDP 回环单独核对了系统时间戳及人为延迟读取。用新建的临时 CrossOver 环境运行合成音频，2.0.2 和 2.0.3 的 Windows 测试构建都能与新接收代码互通，并在模拟中断后继续传声。未把回环测试当成真实 Windows 采集、蓝牙重连或声学端到端测量。

# 声桥 2.0.2 · 2026-12-19

## 局域网短时断音

数据包一阵停顿、随后集中到达时，旧版可能已经耗尽缓冲，还要等更深的队列才能恢复。新版把恢复播放的门槛和长期缓冲目标分开。恢复时沿用起播门槛，后续根据包间隔与欠载动态增加余量。连续平稳后，较高的目标每秒最多回落 1.5 毫秒。前一包为全零的静音间隔不参与学习。非静音且序号连续时，按时间重置队列的门槛由 80 毫秒放宽至 150 毫秒。大幅跳号仍会重置。

队列耗尽时，从近期双声道波形找一个共同周期，按各声道近期峰值限幅，分段衰减。匹配差、中等、强时分别最多延续 8、24、42 毫秒。每次只生成当前需要的部分，原音恢复后用最多 2 毫秒交叉淡入。全零尾音、切换输出和清空队列不会续播旧声音。补音可以减轻突兀感，无法还原缺失内容，敲击、对白和噪声仍有可能听到变化。蓝牙未使用这套补音，Windows 协议和采集逻辑不变。

## 同条件对照

在 lan 目录运行 `go test -run 'TestDeliveryGaps|TestBridgeBoundaries' -v -count=1`。测试使用 Go 播放队列和模拟的 CoreAudio 回调，不打开音频设备。每轮预热 60 秒，48 kHz，512 帧回调，16 个起始相位。左右声道分别使用 220/660 Hz 和 330/990 Hz 组合音。每 10 毫秒交付一批数据，模拟暂停后整批补到，没有主动丢包。连续五次的测试按观察到的到达节奏近似构造，在第 60、61、73、77、85 秒分别模拟 50、60、40、40、100 毫秒的间隔。

按互不重叠的 1 毫秒窗口统计，左右声道的绝对峰值都低于 500（满幅 32768）计为近静音。表中为每轮累计近静音时长在 16 个相位上的平均值。

| 交付间隔 | 2.0.1 | 2.0.2 |
| --- | ---: | ---: |
| 正常 | 0 ms | 0 ms |
| 单次 40 ms | 36.56 ms | 0 ms |
| 单次 50 ms | 36.56 ms | 0 ms |
| 单次 60 ms | 36.56 ms | 1.00 ms |
| 单次 100 ms | 76.44 ms | 39.06 ms |
| 连续五次 | 72.94 ms | 0 ms |

连续测试中，前面的停顿会促使接收端预留更多缓冲，因此后面的 100 毫秒空档比单次测试更容易渡过。组合音容易延续，近静音指标也无法识别所有失真、音高变化和节奏变化。结果只适用于上述测试条件。

沿用下文 2.0.1 的 `lan_latency_test.c` 场景，稳定和普通抖动平均排队仍为 18.07 和 24.43 毫秒。重压平均排队从 66.77 降至 61.43 毫秒，欠载从 10 次降至 8 次，按该测试的静音判据，累计缺音从 308.58 毫秒降至 0。该测试与上表判据不同。均未测量端到端声学延迟。

## 本机诊断

`btmixctl status` 的 `lanMetrics` 和本机 `receiver.log` 中的 `lan` 事件使用相同的数字字段。状态或关键计数变化时记录，持续播放时至少每分钟记录一次。只记录时间、状态及指定计数，不写声音、地址、设备标识或配对密钥。累计值从局域网助手启动起算，助手重启后清零。

- `Queue` 和 `GoalMs` 为输入排队和缓冲目标，单位毫秒。没有打开输出或尚未形成估计时目标可能为零。
- `Gaps` 统计前一包非全零且相隔 24 至 150 毫秒的交付，`MaxGapMs` 是本次状态报告周期内符合观察条件的最长间隔。采集和系统调度也会影响间隔。
- `Stalls` 统计耗尽且有近期有效波形的次数，`ConcealedMs` 统计生成的过渡音时长，`UnfilledMs` 统计过渡用尽后未覆盖的时间，每段只跟踪至约 250 毫秒。静音和重置等情况不会全部计入。
- `Recovered` 为冗余恢复的包数，`Lost` 为播放队列补静音的包数，`Late` 为迟到的包数，`Resets` 为长间隔或大幅跳号引发的重置次数。正常暂停后也可能发生重置。

本机从 2.0.1 更新后，已配对的 Windows 自动重连，无声时输出关闭。未主动启动蓝牙或播放测试音。

# 声桥 2.0.1 · 2026-12-19

## 待机与图标

- 实心图标只跟随蓝牙接收就绪状态。局域网等待、已连接、播放都不再单独点亮图标。菜单与悬停文字仍显示两路状态。模拟菜单测试覆盖局域网单独播放、同时播放、单独蓝牙、停止蓝牙后的图标。
- Mac 待机只等 UDP 数据、界面指令和低频健康检查。通过 CoreAudio 设备列表通知更新输出，替换每两秒轮询。助手无音频时每 30 秒报告一次，界面超过 45 秒未收到报告时重启助手。播放期间保留每秒报告和 12 秒超时。控制消息可立即唤醒阻塞的网络读取。
- 已认证的普通 PCM 包出现非零样本时才打开输出，第一包仍进入播放队列。心跳、恢复包和全零音频不会单独打开输出。连续 3 秒没有非零样本就释放输出，保留已连接会话。短暂停顿继续使用已打开的设备。重新播放时需要重新打开设备，打开耗时依赖硬件。数字静音指全零 PCM，持续底噪可能让输出保持工作。
- Windows 发送程序沿用 2.0.0，登录后自动发现，连接后仍需运行以监听系统声音。已连接时双方会交换心跳。无需重新配对。Mac 需要保持唤醒，正常休眠不受阻止。

## 局域网起播与缓冲

大于 480 帧的回调才使用新策略。起播门槛为 16 毫秒加一轮向上取整的硬件回调时间，保留 90 毫秒上限。未达到门槛时不预先生成跨回调的静音区块。稳定时缩短初始保护期，根据队列波动保留余量。遇到明显抖动时扩大余量，真实欠载后首次加 32 毫秒再起播。较小回调和蓝牙保持原策略。没有更改系统输出区块大小。

`lan_latency_test.c` 直接调用模拟音频回调。每个场景用八个起播相位各模拟 120 秒，48 kHz 立体声，每 10 毫秒一次交付两个 5 毫秒包，发送间隔增大 100 ppm，输出每次 512 帧。起播从第一批 PCM 到达算到首个非零输出样本。平均排队按时间加权，去掉前两秒，包括已渲染未提交的样本。抖动为额外延后 0 至 6 毫秒，约每 150 批额外加 7 毫秒。重压在此基础上每 5 秒再延后 45 毫秒。

| 场景 | 平均起播等待 2.0.0 → 2.0.1 | 平均排队 2.0.0 → 2.0.1 | 欠载总次数 | 累计缺音 |
| --- | --- | --- | --- | --- |
| 稳定 | 42.17 → 25.33 ms | 23.80 → 18.07 ms | 0 → 0 | 0 → 0 |
| 抖动 | 45.92 → 28.00 ms | 25.65 → 24.43 ms | 0 → 0 | 0 → 0 |
| 重压 | 45.92 → 28.00 ms | 69.17 → 66.77 ms | 14 → 10 | 306.88 → 308.58 ms |

重压下中断次数减少，累计缺音时间略增。模拟不包含 Windows 实机采集、网络传播、打开音频设备和驱动输出耗时。实机升级时观察到 Mac 从等待自动进入已连接和正在播放状态，未做声学端到端延迟测量。

`./verify.sh` 含上述回归和回环测试。单独在 lan 目录运行 `SQ_IDLE_TEST=1 go test -run '^TestIdleBudget$' -count=1 -v`，本机一次 15 秒无客户端测试进程累计 CPU 时间 118 微秒。统计范围为本机回环测试进程，不含界面、Windows 和硬件耗电。回环模拟另核对了静音释放、再次播放、待机切换设备与退出。

# 声桥 2.0.0 · 2026-12-19

[首次设置与排查](windows-lan.md) · [Windows 使用说明](../lan/Windows.txt)

## 两路独立播放

蓝牙继续走原监督程序、BTstack、PortAudio 和内置扬声器，32 毫秒起播。蓝牙同时只留一个音源，新蓝牙设备按原配对策略接管。菜单和快捷指令的蓝牙开关、自动停止、刷新缓冲都只操作蓝牙。状态查询另带 `lanState`。旧的总音量和增益偏好不再下发，内部按 100% 和 1 倍运行，每路音量单独保存。

局域网助手单独运行，用独立的队列、输出时钟和 CoreAudio HAL 输出单元。通过本地管道接收配置，按持久 UID 找输出，不更改系统默认输出。首次优先选名为「多输出设备」的多输出设备，或唯一的多输出设备。目标消失时等它回来，用户也可手选其他设备。若输出停止回调或 UID 不符，关闭后重试。休眠时关闭助手，唤醒后依照保存的开关恢复。后台耳机静音逻辑由用户已有方案负责。

两路同时指向内置扬声器时由 macOS 叠加。没有共享的全局限幅器，两路大音量叠加可能过响。蓝牙接管系统控制器期间无法依赖系统蓝牙耳机。局域网播放不要求启动蓝牙接收。

## Windows 到 Mac

- 发送端为 Go 编译的 Windows x64 托盘程序。安装在当前用户的本地应用目录，确认后写入当前用户登录启动项。只在验证 Mac 后打开默认多媒体播放端点的 WASAPI 共享回环。每 3 毫秒检查数据，每 2 秒检查设备变化，故障后重试。受保护的声音可能无法录入。不会自动静音 PC。
- 支持 16、24、32 位整数和 32 位浮点播放混音。单声道复制，多声道取前左右并加入约 0.707 倍第三声道，建议立体声。48 kHz 直接量化，其他采样率用带 Blackman 窗的低通插值，随降采样比例增加滤波长度。静音尾部保留最多 10 个连续静音包。采集停止 35 毫秒后补齐残包，避免短提示音未到起播门槛。
- 两端共用导出时生成的 32 字节随机配对密钥。Mac 文件权限为 0600，Windows 用当前用户 DPAPI 保存副本。私人导出 ZIP 包含明文密钥，须安全转交并在安装后删除。重复导出不轮换密钥，撤销后再导出会换新。只支持一台活跃发送端。
- Windows 每秒向私有 IPv4 网段广播发现请求，认证成功改用单播。Mac 监听 UDP 48572。双向 HMAC-SHA256 认证，音频和恢复包使用 AES-256-GCM，按会话生成音频密钥，分开记录两种包的序号和 64 包重放窗口。有效期 4 秒，断线后自动重新发现。无公网中继，不做端口映射。受网络广播策略和系统授权影响。
- 每包 240 帧，48 kHz、16 位双声道 PCM，时长 5 毫秒。每两个音频包额外发送一个异或恢复包，持续音频含恢复数据约 2.30 Mbit/s，算上协议头、UDP 和 IPv4 约 2.44 Mbit/s。正常包直接入队。缺包时最多等约 4 毫秒或两个后继序号，能及时取得相邻包和恢复包则重建，超时补静音。连续多包丢失、起播首包丢失、超时及大跨度跳号都可能中断。
- 接收复用 `mixer.c` 的重采样、积压保护和节奏调节。局域网基本起播门槛 20 毫秒，大于 256 帧的回调再加一轮回调余量。正常运行时内部平均目标最低 15 毫秒。菜单状态的提示文字显示输入排队和修复统计。数字不含尚未提交的区块、源端采集、设备缓冲等环节。

## 验证范围

构建需要 Go 1.25 以上，未引入额外 Go 模块。执行 `python3 build_app.py --output build/声桥.app`、`./verify.sh`。可在 lan 目录额外执行 `go test -race -count=1 ./...`。可选的 `python3 lan_cross_test.py` 依赖本机 CrossOver，使用新建临时环境和合成音频，仅走本机回环。

- 菜单测试同时启动两条模拟链路，切换局域网开关并模拟蓝牙退出、恢复缺失和报错。配对导出使用临时假密钥，另核对压缩包权限、内容和应用不含私人配对。
- 100 秒的合成测试分别以 120、128、256、480、512、1024 帧回调，输入以 10 毫秒为一批，采集时钟间隔扩大 100 ppm。固定随机种子下分别测稳定和抖动，去掉首秒后 12 组均未出现缺音。测试测量的是模拟样本和内部排队。另测三个采样率下 2 毫秒短提示音及其间的静音。
- 跨平台回环测试覆盖 Windows 测试程序的本地文件更新、加密存储、子进程启动、模拟音频到 Mac 回调的左右声道和音量，以及中断 5.1 秒后的自动恢复。没有运行真实 Windows 安装流程，未设置真实登录项。
- 仍需实机核对 Windows 采集、同网段自动发现与权限、登录自启、耳机切换、同时外放、休眠唤醒和长时间稳定性。没有实测端到端延迟，尚不能给出与 AudioRelay 的比较结论。

# 声桥 1.1.5 · 2026-12-19

## 自动调节缓冲与播放时钟

仍以 32 毫秒起播，保留 1.1.4 的重采样。120 帧输出时每 2.5 毫秒观察输入队列和已生成未送出的声音，每秒计算平均值、低点和高点。前两秒沿用原来的速度调整。之后根据平均值相对目标的偏差平滑调整重采样速度，修正上限为 ±0.3%。不更改设备时钟，不新增用户设置。

日常目标一般至少为 25 毫秒，包含已取出待送出的部分。平均值与最低点相差超过 20 毫秒时提高余量。最近 32 个观测窗口内出现三次此类波动时，保留较大余量约 50 秒。平稳后目标每秒最多下调 0.75 毫秒，接近 160 毫秒积压上限时另留空间。发生欠载后提高重新起播门槛，短期内再次耗尽会加大保护，最高 90 毫秒。480 帧回退仍用 1.1.4 的控制规则。

状态中的 targetMs 是起播或重新起播门槛。回放报告的 queue_ms 仍按原有口径每 10 毫秒采样输入队列，不含已生成未送出的部分。二者都不能作为游戏端到端延迟。自动报告继续比较 32、30、35 毫秒，各档也相应改变稳定期的缓冲目标。

## 验证

- 构建后执行 `./verify.sh`。新增 `pacing_test.c`，覆盖 44.1 和 48 kHz、±400 ppm 及无偏差的模拟发送时钟、两次停顿、恢复、刷新及 480 帧回退。每 20 毫秒稳定送包、两端时钟相同时，90 秒模拟的最后 30 秒平均输入排队 18.75 毫秒。
- 同一份约 175 秒的本机到达记录，用 1.1.4 和 1.1.5 各自的混音器，模拟 120 帧输出。起播时刻从 0 到 9.75 毫秒每隔 0.25 毫秒取一次。40 次平均排队从 30.20 降到 22.78 毫秒，累计欠载从 8 次降到 0 次，两版均未丢帧。这是同一段数据的多次回放，不能推算实际发生概率。
- 按 `mixer_stress.c` 的合成场景先将重新起播门槛推至 90 毫秒，随后恢复稳定 10 毫秒送包。门槛降到 32 毫秒且队列不超过 32 毫秒用时从 720 秒降至 89 秒，期间均未新增欠载或丢帧。
- 取舍在于严重干扰时可能有更长的排队。每 3 秒人为延后 60 毫秒的合成测试中，10 个起播时刻合计欠载从 28 次降至 20 次，平均排队从约 64 增至 70 毫秒。模拟不能保证真实 NS2 的听感、延迟、功耗或所有设备上的稳定性。

# 声桥 1.1.4 · 2026-12-18

起播和回落下限仍为 32 毫秒。输入不超过 48 kHz 时，使用 32 点 Blackman 窗 sinc 插值，在预先计算的 257 组系数之间插值。只用已经到达的数据。起播、刷新或跳过积压后缺少历史、即将耗尽或输入超过 48 kHz 时沿用线性插值。音频线程不分配内存。极端积压裁剪时丢弃尚未送出的旧区块，避免旧音残留。

通常仍按 10 毫秒生成音频。已起播且剩余不足 11 毫秒时，将这个区块分成四次生成，尽可能用上区块中途到达的数据。真正耗尽时仍提高缓冲目标。使用 480 帧回退输出时，四次计算在同一次回调内完成，无法获得相同的等待窗口。离线报告按 120 帧回调模拟，仍在原来的 10 毫秒采样点统计队列。

## 验证方式和限制

- 构建后执行 `./verify.sh`。新增 `quality_test.c` 通过完整混音输出比对解析正弦波。44.1 和 48 kHz 各测 10 个频率，100 Hz 至 20 kHz，每个双声道音调持续 2 秒。以相同采样时刻的理想波形为基准，各频率等权汇总均方根误差。旧版线性插值与 v1.1.3 实际输出核对一致。44.1 kHz 误差从 3409.52 降至 261.53，48 kHz 从 2941.32 降至 2.09，单位为 16 位 PCM 的采样值。高频对结果影响很大，低频改进较小。测试未经过 SBC、扬声器和人耳，不能用这个比值表示听感提升。
- 新增测试覆盖中途到包、真实耗尽和裁剪时旧缓存失效。本机一次约 175 秒的到达记录，以 0 至 9.75 毫秒每隔 0.25 毫秒起播，用同一 120 帧模拟器分别运行 v1.1.3 和新版混音器。40 次合计欠载从 3 次降至 0 次，平均起播均为 44.875 毫秒，两版均未丢帧。各次模拟共用同一份数据，不能推算实际发生概率。
- 在升级时刚保存的另一份记录上，按 0.5 毫秒间隔独立复测 20 次。欠载合计从 9 次降至 4 次，平均起播均为 44.75 毫秒，平均输入排队从 34.45 降至 30.15 毫秒，两版均未丢帧。仍有断音风险。
- 本机离线连续渲染 20,000 组，每组 4 次 120 帧回调，平均计算时间从约 6 微秒升至 12 微秒。尚未验证真实 NS2、扬声器听感、长期功耗或游戏端到端延迟。

# 声桥 1.1.3 · 2026-12-17

起播、刷新和单音源恢复的缓冲目标改为 32 毫秒。欠载时仍增加 15 毫秒，上限 90 毫秒。稳定播放时每分钟最多回落 5 毫秒，最后一步从 35 降到 32。保持 120 帧输出及 480 帧回退。

停止后的离线比较以 32 毫秒为基准，另测 30 和 35 毫秒。旧报告可能仍以 30 为基准，读取时核对每组首行。该选择来自一次本机到达节奏的离线模拟，不能保证真实游戏延迟或断音次数。

# 声桥 1.1.2 自动对比

本次保持单音源、120 帧输出、原有缓冲算法和全部设置。音频输出回调没有增加任何记录或测试步骤。

## 平时如何工作

接收期间在解码后记录相对时间、采样率、帧数和临时片段编号。环形数组最多存最近 65,536 条，共 1 MiB。记录不含声音、蓝牙地址、设备名或配对资料。更换音源、重新播放、刷新缓冲、重配采样率、长间隔时分段，不跨会话识别设备。

停止接收后保存最近一份有数据的记录。只有正常停止、已确认系统蓝牙恢复且程序仍在运行时才启动低优先级离线测试。再次开启接收或退出会请求终止对比。不会联网、发声或自动修改设置。

本机 Application Support/BluetoothMixer 目录的 arrival-v1.bin 和 comparison-v1.csv 分别保存最新的记录和最近完成的报告。文件权限 0600，成功写入时覆盖上一份。若上次分析被中断，旧报告可能仍在，使用前核对修改时间。备份和源码包不包含这两个文件。

## 怎么判断

每次从末尾抽取合计最多 180 秒，每段至少 5 秒。用合成样本按实际解码到达时间重放。比较 30 毫秒现用目标与 25、35 毫秒候选，各模拟 3 个输出启动时刻。报告每行记录起播、平均队列、欠载、静音帧、最长连续静音及丢帧。eligible 为 1 表示单行对比中这些稳定性指标及起播均未变差，且平均排队至少缩短约 0.5 毫秒。需要再看其他时刻和片段才能决定是否采用。没有自动更新，也没有引入新的时钟算法。

## 本机验证

- 两次各 300 万次的独立记录测试，平均每条约 17 纳秒。写满 1 MiB 后，停止时保存约 0.5 至 1.4 毫秒。180 秒合成节奏跑 9 轮约 1.1 秒。实际负载会随机器状态变化。
- 两个版本双声道输出 28,800,000 字节逐字节一致。配对、切换、恢复、快捷指令、并发及输出回退模拟通过。另验证了报告权限、损坏输入、记录覆盖、分段、断音识别、模拟恢复失败时不分析和取消分析。
- 以上为自动测试。尚未接入真实 NS2，不能证明长期游戏体验、耗电或端到端延迟没有变化。
- 安装前已备份并解压核验 1.1.1，私人设置及配对资料另存于本机。安装后已比对程序、设置、配对资料和运行状态。恢复旧版时先停止接收并退出，再解压备份替换应用程序中的声桥。

## 1.1.1 · 2026-12-14

声桥为每个音源预留一个 480 帧的立体声区块。每隔 10 毫秒按原来的规则读取队列、重采样、判断欠载和调整目标。每块的前 120 帧立即送出，之后每次送出 120 帧。没有额外等待一整块的步骤。音量和增益按每次回调应用。清空、暂停、切换和改变采样率时先停止使用旧区块。统计中的 bufferMs 只计算输入队列，不包括已取出、待送出的部分。outputMs 只反映 PortAudio 对本次回调首帧的时间估计。

快速输出无法打开或启动时立即重试原来的 480 帧。一次输出期间若 PortAudio 至少两次报告输出欠载，关闭后同一接收进程下一次打开输出会用 480 帧。不会为了调整回调主动打断播放，不写用户设置。停止接收再重启时重新尝试 120 帧。每秒回调由 100 次增加到 400 次，尚未验证长期功耗和重负载下的稳定性。

构建后运行 ./verify.sh。新增的 output_test.c 以模拟 PortAudio 验证输出失败、切换、清空、音量、暂停和回退。mixer_stress.c 增加 120 帧的并发压力测试。本机通过静音输出对比与离线模拟，未验证真实蓝牙链路或游戏端到端延迟。

## 1.1.0 · 2026-12-14

运行 `python3 build_app.py --output build/声桥.app` 后执行 `./verify.sh`。编译会清理指定构建目录中的旧目标。音频回调直接消费独立环形队列，日常写入和读取无需互等，移除与重置时由控制线程等待旧回调结束。稳定且有足够剩余音频时每 60 秒尝试降低 5 毫秒目标，最低 30 毫秒。保留断粮时自适应增量和 160 毫秒积压保护。

启动前用保存的配对开关初始化引擎。读取最后的恢复回执后才判断退出结果。日志移除设备地址并在写入时轮换。保留单音源自动接管、已信任设备重连、音量与备注、20 秒断开自动关闭及快捷指令。

模拟 600 秒稳定送包后，缓冲目标从 90 毫秒降到 40 毫秒，没有新增欠载或裁剪帧。原有功能、1000 次并发切换、模拟正常停止、缺少恢复确认及非零退出均通过。线程、地址与未定义行为检查仅针对混音压力测试。未开启真实蓝牙接收或测量实际游戏延迟。

# 声桥 1.0.8 source

Native menu-bar A2DP receiver for the owner's tested Apple Silicon Mac. Runtime consists of AppKit/Swift UI, native C session supervisor + guardian, BTstack with a native Skywalk HCI/ACL transport, SBC decoders and per-source mixing, CoreAudio through bundled PortAudio, and a native Bluetooth-power helper. Python is only a build/test tool.

## Rebuild offline

Requires Apple Silicon macOS, Xcode Command Line Tools (clang/swiftc), CMake 3.20+, Python 3 and Go 1.25+ for the 2.0 build. The pinned source subset and arm64 PortAudio 19.7.0 header/dylib are included in `vendor/`; no Homebrew or online checkout is needed during compilation.

```sh
python3 build_app.py
```

Default build directory is `build/`; app output is `../声桥.app`. Override with `--build-dir` or `--output`. Optional dependency overrides: `--btstack-root`, `--portaudio-root`. Normal app launch starts receiving OFF. There is no installation script to run for ordinary use: quit the old app, copy the new .app to Applications, then open it.

The original deployment-only helper is intentionally omitted from this public repository. Quit the old app and manually copy the newly built app to Applications; building does not install or start reception.

## Offline checks

```sh
./build/mixer-test
./build/receiver-control-test
python3 supervisor_test.py ./build/session-supervisor
xcrun swiftc -swift-version 5 -parse-as-library ReceivingControl.swift ReceivingControlTests.swift -o ./build/receiving-control-test
./build/receiving-control-test
xcrun swiftc -swift-version 5 -parse-as-library ReceivingControl.swift LocalControlServer.swift ControlTestHost.swift -o ./build/control-test-host
xcrun clang -fobjc-arc -Wall -Wextra -Werror -Wno-unused-function -DBTMIX_TEST_SOCKET=1 btmixctl.m -framework Foundation -o ./build/btmixctl-test
python3 control_ipc_test.py ./build/control-test-host ./build/btmixctl-test
```

Mixer tests cover independent 48/44.1 kHz sources and actual two-tone summed output, source/master gains, saturation/mute, stale burst trimming, recovery when another playing source pauses or disconnects, and FLUSH preserving controls while removing old PCM. These do not connect Bluetooth or measure resource use.

Pairing tests must use a fresh temporary directory and synthetic keys only. Run `pair-store-test <directory> write`, then `read`, `delete`, `empty` as separate invocations; verify directory 0700 and file 0600. Never run this against actual user pairing data.

`bluetooth-mixer-engine --check` only verifies that a built-in output device exists. Do not directly start the engine: use the app/supervisor, which owns and restores the controller state.

## Architecture and compatibility

- Receiver volume state is keyed by Bluetooth address and shared by A2DP and AVRCP, which may establish in either order. A volume command arriving before audio configuration is retained, and either profile may reconnect without losing a surviving profile's association. Both absolute-volume commands and volume-up/down button presses adjust the received PCM independently of the macOS system volume. Target notifications are initialized to the retained volume when AVRCP connects.
- `receiver-control-test` uses the production receiver callbacks, vendored event layouts, fake BTstack/library boundaries and the real PCM mixer. It covers both profile orders, early volume, mute/max, relative press/release and clamps, an unrelated control ID, profile reconnection, and actual PCM output amplitude. It does not test real over-the-air negotiation or certify Windows, Android, iOS or Switch compatibility. The original receiver fails the AVRCP-before-A2DP regression. The contributor reported Windows/MSVC C11 tests with a test-only SRWLOCK adapter. The integrated app was also built on macOS. Hardware behavior remains unverified.
- The menu's Bluetooth-name setting is saved in UserDefaults and passed through the supervisor's inherited environment as `SHENGQIAO_BLUETOOTH_NAME`. The engine validates 1–64 UTF-8 bytes with no control characters before startup and uses the same stable buffer for GAP local name, EIR complete local name and A2DP SDP service name. The ready event JSON-escapes the configured name. Editing is enabled only with reception off; changes take effect at the next start. Remote operating systems may cache names until their pairing is removed and recreated.

- UI communicates with a broker via stdin/stdout JSON; a separate guardian holds the exclusive file lock and controls restoration. Broker disappearance, EOF and missed heartbeats end the engine; there is no five-minute session timeout.
- HCI/ACL channels are looked up dynamically in IORegistry. `native_channel.c` uses the private Skywalk channel ABI; no guessed kernel offsets, system binary patches, SIP changes or daemon unloads.
- Receiver dynamically provisions SBC A2DP endpoints, has per-peer AVRCP volume state, and persists its own link keys atomically per local controller. More than one actual link is verified; maximum physical concurrency is not established.
- Windows 11 service negotiation failed with unused ERTM capability advertisement enabled. Disabling `ENABLE_L2CAP_ENHANCED_RETRANSMISSION_MODE` and refreshing Windows service enumeration resolved this on the tested PC. Existing SDP records were queried successfully and playback was manually confirmed.
- As of 2.0.14 the receiver builds the pinned upstream SDP server directly. The local SDP, L2CAP, link and HCI trace prints were removed.
- Per-source decoded queues start at 30 ms. Actual starvation raises only the affected target in 15 ms steps, capped at 90 ms. Queues above a fixed 160 ms stale-data bound trim to target. A stream stopping/disconnecting restores the last playing survivor to 30 ms and trims its queue; FLUSH empties current decoded queues and partial media fragments and restores 30 ms while preserving pairing/connections/volume. The guard is larger than in 1.0 because the old 80 ms bound repeatedly clipped normal delivery bursts in the reported concurrent playback session. It does not flush source-device or controller queues or promise an end-to-end latency value.
- `outputMs` uses PortAudio output timing, not a loopback or acoustic latency measurement. Diagnostic queue counters are audio correctness data, not power/CPU benchmarks.

Mac16,1 / M4 was originally verified on macOS 27.0.1 (26A434). After upgrading to 27.2 (26B118), the user reported normal operation; the 1.0.2 lifecycle/control checks are recorded in the release validation document. The declared minimum build target 14.0 is not a compatibility certification. A future macOS update may restrict these private channels; repairs cannot be guaranteed.

## 1.0.2 same-user remote control

Use the bundled native client from iPhone/iPad Shortcuts' Run Script over SSH, as the logged-in Mac user without sudo:

```sh
"/Applications/声桥.app/Contents/MacOS/btmixctl" on
"/Applications/声桥.app/Contents/MacOS/btmixctl" off
"/Applications/声桥.app/Contents/MacOS/btmixctl" status
"/Applications/声桥.app/Contents/MacOS/btmixctl" toggle
```

The GUI owns a mode-0600 Unix socket in its mode-0700 Application Support folder. Both ends check the peer UID. The protocol accepts only the four commands, with bounded reads/client counts/timeouts. There is no new TCP listener. `on`/`off` are idempotent; successful replies wait for actual readiness or supervisor completion/restoration. A new conflicting target supersedes a pending request. JSON `ok:true` returns exit 0; failures return 1 with a code/message. `status` distinguishes requested state from actual readiness. `on`/`toggle` can launch the app through LaunchServices; `off`/`status` do not launch a closed app. An orphaned guardian lock is allowed to finish recovery before a new start.

The Mac must be awake with the same user logged into the GUI session. SSH transport, authentication, network reachability and wake-on-demand remain OS/user configuration. This release does not configure SSH, create credentials, add a daemon, or expose native App Intents actions in the Shortcuts library.

Bluetooth authorization is checked before starting the supervisor. If undetermined, the app activates and requests permission using CoreBluetooth, without scanning or connecting through it; the temporary manager is released before reception starts. If denied, the app reports the Privacy & Security setting to enable. Ad-hoc rebuilds can invalidate a previous Bluetooth grant; a one-time local approval may be needed for each changed build. `needs_bluetooth_permission` indicates that approval is still pending. This avoids killing a helper while its system permission request is delayed. The supervisor also resets its own SIGCHLD disposition so it can reap children regardless of caller signal settings, and emits bounded failure metadata for its power helper.

Controller tests cover duplicate requests, restart during restoration, cancelled startup and failure/retry. Native socket/client tests use a fake radio-free host and cover concurrency, malformed input, abandoned clients and stale sockets. Supervisor tests use fake helpers only, including inherited ignored SIGCHLD. No test in these suites opens Bluetooth or measures power/resources. See the release validation document for actual hardware checks and mobile-side verification limits.

## Licenses and privacy

Retain BTSTACK-LICENSE.txt, PORTAUDIO-LICENSE.txt, APACHE-2.0.txt, SBC-NOTICES.txt and upstream headers. BTstack's supplied license permits personal noncommercial use and requires separate handling for commercial use. Pairing files, user logs, Bluetooth addresses and audio recordings are excluded from this source bundle.

## 1.0.1 notes and regression evidence

Each connected source has a native 备注… button. The modal field stores a local alias under name.<stable Bluetooth address> in the existing app preferences. It is used immediately and after reconnect/restart; an empty value removes the alias. It never changes the Bluetooth-advertised remote name, pairing data or transport commands. Input is normalized to one line and capped at 64 composed characters. UI automation remains unavailable for this app; the user confirmed the remark button/save works and Windows stutter improved on the installed 1.0.1.

The user confirmed 1.0 FLUSH and latency recovery after stopping mixing, and reported slight Windows stutter. Audio metadata showed repeated source underruns/trimming while PortAudio reported zero output underruns. A deterministic 30-cycle / 100 ms delivery-burst simulation with the previous mixer produced 30 source underruns and 100829 discarded frames. With 1.0.1 it produced 2 initial adaptation underruns, no discarded frames and no silent samples in the final burst. This is a functional audio-queue simulation, not an end-to-end latency or resource benchmark. A new regression covers burst delivery plus reset to the low-latency target on pause/FLUSH; all original mixing tests remain passing.

## 1.0.3 product rename

Display name, menu/help/accessibility labels and app bundle filename are now 声桥. CFBundleIdentifier, executable identifiers, Application Support/Logs paths, stored preferences, controller pairing DB, Bluetooth-advertised Mac Switch Speaker name and the audio backend remain unchanged. Update SSH scripts to /Applications/声桥.app/Contents/MacOS/btmixctl. The companion native shortcut is 声桥开关: one SSH action toggles once and queries actual state, then a Show Alert action displays its result. Credentials stay inside the user-owned shortcut; this source archive contains no credentials or exported private shortcut.

## 1.0.4 remark focus fix

The custom menu button now ends tracking without animation, then schedules the remark dialog in the default run-loop mode. In the modal run-loop mode the alert explicitly becomes key and assigns/selects its editable field. This prevents opening the modal alert from inside the still-active menu tracking callback. Audio/session/control code and alias storage remain unchanged. Physical keyboard and IME behavior still require user confirmation; no UI access workaround or global keyboard hooks are used.

## 1.0.6 single-source automatic takeover

A new Classic audio peer is accepted and automatically takes over, without requiring any action on the Mac or manual disconnection of the previous source. At the new ACL request, old PCM/fragment queues are stopped and cleared and old connected ACL handles are disconnected. A previously pending peer completing after a newer request is disconnected as superseded. The latest requested peer alone may configure/start/play audio. The UI reports only that current peer.

Controller disconnect is asynchronous, so ACLs and SBC endpoint slots may briefly overlap during handover. Spare endpoints are created only if none is available for the incoming handover; this does not permit simultaneous playback. Media and stream-start callbacks reject stale ownership; old source queues stop immediately at handover. Persistent pairings, gain, remarks and SSH commands remain unchanged. The existing 30 ms initial/starvation-adaptive buffer is retained. No end-to-end latency measurement or guarantee is made.

`receiver-policy-test` uses the real receiver/BTstack and synthetic HCI events to verify B is admitted while A disconnects, A can switch back, latest pending request wins, and failed attempts can retry. No Bluetooth hardware or real pairing DB is opened. Runtime status reports connectionLimit=1 (current audio source) and switchingPolicy=newestWins.


## 1.0.7 trusted-device reconnection

“允许新设备配对” gates unknown addresses only. Known devices may reconnect and repeat SSP confirmation while it is off. Unknown ACL requests are rejected before takeover so they cannot interrupt the active known source. With the switch on, newest-device automatic takeover remains unchanged.

Successful SSP on an admitted connection adds its address to a private per-controller `.trusted` sidecar, independently of whether the peer requests bonding. Existing saved link-key addresses are migrated automatically. Link keys and their file format are unchanged. The address-only sidecar is atomic, mode 0600, and excluded from releases. A device with neither a saved key nor trust entry needs one successful pairing with the switch on. Failed SSP never adds trust. Address recognition is a convenience policy, not cryptographic proof of identity when fresh Just Works pairing is accepted.

`receiver-pairing-test <temporary-directory>` uses a fake transport with the real receiver/BTstack and checks actual 0x042c/0x042d confirmation commands, no-bond trust persistence, failed pairing and unknown-device gating. A test-only translation unit sets the fake stack state; the production engine compiles upstream hci.c directly and has no test-state hook. Physical NS2 reconnection with the switch off still requires user validation.

## Public-source rebuild note (2026-11-04)

Fresh offline app build/signature verification passed. The bundled PortAudio dylib records LC_BUILD_VERSION minos 26.0 (SDK 26.0); this takes precedence over any impression of a macOS 14 compatibility promise from the project build target. The library marker is a binary constraint, not evidence that the complete app supports macOS 26. The actual development and use environment is macOS 27 on an M4 MacBook Pro; macOS 14–26 compatibility has not been verified. Building and synthetic tests do not start the receiver.

## 1.0.8 restore Bluetooth after disconnect

The menu option is enabled by default and stores the user's selection. The app starts the 20-second grace period only after an A2DP source was connected in the current session and there are no connected audio sources. Playback pause retains the connection. Reconnection cancels the countdown; an admitted connection request starts a fresh grace period while setup completes. Disabling the option clears the pending deadline. After the grace period, the UI requests the normal supervised stop, restoring the Mac's previous Bluetooth power state.
