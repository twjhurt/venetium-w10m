# venetium-w10m

**Venetium for Windows 10 Mobile**：Chromium 150 —— [Venetium](https://github.com/hamed7ir/venetium)（面向老式 32 位 ARM Windows 平板的 Chromium）的引擎 —— 作为 Lumia 时代手机的 UWP 浏览器，界面沿用 Chrome 自身布局并按 Chrome for Android 的方式排布。移植方式与 [gecko-w10m](https://github.com/Computershik73/gecko-w10m) 将 Gecko 带到手机上相同。

> **状态：可用，早期。** 每天在 HP Elite x3（Direct3D 特性级别 11_1）和 Lumia 650（特性级别 9_3，1 GB 内存）上运行。
> 预期会有粗糙之处；日志有助于排查（见 *反馈问题*）。

English documentation: [README.md](README.md)

## 本分支的功能修改（twjhurt）

在原移植版（作者 Ilya Vysotsky）基础上，本分支新增以下功能与修复（对应补丁 `patches/w10m/0095`–`0111` 与 shell 侧改动）：

- **中文界面语言**：Chrome 语言包新增 zh-CN；"Windows 10 Mobile" 菜单等 shell 界面标签跟随 `chrome://settings` 中选择的语言显示中文或英文（读取浏览器进程解析的应用语言，而非系统 UI 语言，因此在 Chrome 里手动切换语言即时生效）。
- **中文输入法（IME）**：页面输入框改为 `CoreTextEditContext`（微软自定义编辑控件的标准方式）。中文（以及日文、韩文等）候选词可以正常组词、翻页、选字上屏；此前输入框是隐形的 XAML TextBox，每敲一键都会强制结束组词并直接上屏。
- **弹窗不再超出屏幕**："要打开…吗？"等外部协议弹窗在手机竖屏下不再被右侧截断。弹窗的最小尺寸、初始居中尺寸和模态弹窗边界全部以 shell 上报的真实屏幕工作区为上限封顶（此前 aura 会把任何更小的窗口强制顶回最小尺寸，导致历次修复无效）；程序名与来源超长时省略号显示，消息文本按固定宽度自动换行，横竖屏旋转后同样正确。
- **下载确认弹窗**：除"另存为"（右键链接/图片另存为、网页另存为）外，所有下载先弹窗询问——"下载 / 取消 / 拷贝链接"，弹窗内以小字显示完整下载链接（文件名会撒谎，地址不会）；确认或取消后立即提示"已开始下载 / 已取消下载"（与"链接已拷贝"同款反馈）。文案跟随界面语言（中/英）。
- **气泡随屏幕自适应（横竖屏）**：密码气泡（"要保存密码吗"等）与对话框一样以屏幕工作区封顶，不再超出屏幕；空间不足时头部插图按剩余空间等比缩小（仍不足则隐藏），省出的空间全部让给用户名/密码行——字段行始终优先完整显示，实在放不下时内容区可滚动。
- **手机充当安全密钥（通行密钥）**：安装包声明 `bluetooth` 设备能力，引擎的 BLE 扫描器得以收到"用作安全密钥的手机"广播的加密广告——第三方网站的二维码登录（"使用内置安全密钥的手机或平板电脑"）从此可以连通本设备（两端仍需能访问 Google 的中继服务器）。
- **内置去广告规则随包发布**：EasyList 与 EasyPrivacy 的转换产物 `filters.dat` 已随安装包附带（此前需自行用 `tools/build-filters.sh` 生成），装上即全局生效；"屏蔽此站点上的广告"开关也随之真正可用。
- **通行密钥二维码弹窗适配屏幕**：WebAuthn 扫码登录（"使用内置安全键的手机或平板"）的弹窗内容超出屏幕时可滚动；二维码本身按弹窗实际可视空间等比缩小（不超过弹窗可视高度），横屏下也能完整显示、正常扫码。
- **任何窗口都不超出屏幕**：aura 的 `Window::SetBounds` 作为最后一道闸，把每个窗口的边界收敛进根窗口区域，兜住之前钳制层够不到的对话框。父链尚未挂到根窗口的窗口直接放行——这正是站点信息里"查看证书"（`chrome://certificate-viewer`）能正常打开而不再闪退的原因。
- **应用安装即自动钉到"开始"**：Web 应用安装完成的瞬间，它的磁贴（应用图标与应用名）自动出现在"开始"屏幕——无需手动固定菜单。卸载应用时，它的磁贴同步从"开始"移除（钉贴用的图标缓存文件一并清理）。
- **扩展页面从文件加载**：`chrome://extensions` 新增 *Load from file (.zip/.crx/.user.js)* 按钮，按下弹出手机的文件选择器；选中的 .zip 解压进未打包扩展目录，.crx 与 .user.js 走安装器——与往页面上拖放文件同样的三类文件（手机上没有拖放）。
- **锚定气泡不再超出屏幕**：锚在工具栏按钮上的气泡（扩展菜单、书签气泡等）在尺寸封顶之后再做位置钳制，收入屏幕工作区——此前只封宽度，气泡比锚点左侧空间宽时（竖屏下的扩展菜单）整体滑出左缘、标题被截。位移经由箭头偏移施加，箭头仍指向原锚点。
- **地址框胶囊自动让位**：`chrome://` 页面下地址框图标会带上产品名胶囊（"Venetium"）。当胶囊连同完整文字会把地址挤到最小宽度（10 个字符）以下时，文字收起、缩回纯图标，URL 保持可读；判定在每次布局定型后重算，进出地址栏不会引起一次翻转。没有默认搜索引擎时，空地址框也不再空白，显示占位文本"搜索 Venetium 或输入网址"。
- **光标手柄保持在建议列表之上**：地址框文字的蓝色泪滴手柄，其圆头不再被下方的建议行遮住。手柄与建议弹窗是同一父窗口下的兄弟弹窗，层序原本只由创建顺序决定——输入法提交时建议弹窗会销毁重建，晚于手柄创建，于是盖住了手柄下垂的部分；现在弹窗每次显示时，所有标记为浮动的窗口（手柄、菜单）都会重新排到它之上。
- **"关于此移植版"说你的语言**：对话框内容跟随浏览器语言（中文/英文，与菜单文字的判定同源），并新增本分支维护者（twjhurt）的分节与源码链接；原作者与上游致谢保持原样。
- **"图片另存为…"不再重复确认**：右键图片另存为不再弹"要下载此文件吗？"——它与"链接另存为"一样被标记为用户主动的保存，直接走手机保存选择器；页面自行发起的下载（点击链接、脚本、重定向）仍会先询问。
- **"复制日志"说明去处**：中文菜单项原为"将日志复制到图片"，易读作"把日志变成图片"；现改为"将日志复制到'图片'文件夹"，复制完成的提示也跟随浏览器语言显示中文。
- **构建辅助脚本兼容性**：midl 对等价 tlb 的差异降级为警告；icacls 的 GBK 输出按容错解码；Rust std 的 rlib 查找在工具链与源码树位于不同盘符时不再报错；ATL 头文件目录缺失时只要 include 存在即可用（Chromium 自抛异常，不需要 atls 库）。方便在本机环境完整复现构建。

## 功能一览

- **Chrome 自身界面**，如同 Android 手机：主页、地址栏、新建标签页、标签计数（标签网格）与菜单；输入时地址栏占据整个工具栏；手机返回键依次关闭菜单、对话框、标签网格，退出全屏或地址栏，再回退标签历史。菜单 → *Windows 10 Mobile* 提供：地址栏置于底部、页面向下滚动时隐藏工具栏、AMOLED 纯黑主题。
- **桌面版站点**，如同 Chrome for Android：可按站点从菜单开启，也可全局开启（*Windows 10 Mobile* → *默认桌面版站点*）；Chrome 应用商店始终使用桌面版。自定义 User-Agent：在 *引擎开关* 中设置 `--user-agent=...`。
- **已安装应用**（PWA）可从窗口菜单固定到"开始"屏幕；菜单中 *Apps* 列出全部。
- **扩展**：可从 Chrome 应用商店安装（Manifest V3，如 uBlock Origin Lite）。
- **后台媒体播放**：页面播放的声音在浏览器最小化或锁屏后继续，并显示在锁屏与音量面板 —— 标题、艺术家与封面来自页面或标签页 —— 支持播放、暂停、上一首、下一首。
- **摄像头、麦克风与位置**权限（视频通话、地图）：站点获准后，手机首次会征求系统级同意，或打开该权限被关闭的设置页。
- **Continuum**：外接显示器时按鼠标布局（标签条、后退、前进、刷新），站点获得桌面页面；USB 或蓝牙键盘可输入。
- **尽可能启用 GPU**：通过 ANGLE 在 Direct3D 11 上合成与光栅化，支持特性级别 11 与 9_3 的机型（Lumia 550/650 级，Adreno 304），驱动拒绝时回退软件渲染。
- **硬件视频解码**：手机解码器上的 H.264（特性级别 9_3 最高 1080p30，站点被告知 60 帧不流畅）；VP9 与 AV1 降级，让站点发送 H.264。
- **JavaScript JIT**：V8 编译器配合 `codeGeneration` 能力提供的可执行内存。
- **内置广告与跟踪拦截**（Venetium 自带）：EasyList 与 EasyPrivacy 经 Chromium 子资源过滤，默认全部站点生效，可按站点关闭（菜单 → *在此站点屏蔽广告*）。
- **下载**：保存到手机 `Downloads\Venetium`，或 设置 → 下载 → 位置 中选择的文件夹（仅开启 interop unlock 时经存储 API 移动，与 gecko-w10m 相同）；*另存为* 走手机保存选择器；每个下载开始与结束都有通知，*在文件夹中显示* 打开文件夹（首次需授权：应用无法直接打开 `Downloads\Venetium`）。下载在后台继续。上传走手机文件选择器。
- **Chrome 自有页面**（历史、设置、下载、书签等）按手机宽度以窄版布局呈现。
- **内存**：32 位地址空间单进程；后台标签在达到手机内存上限前卸载，并向 Chromium 转达手机自身的内存压力。

## 安装

1. **Windows 10 Mobile 1703 (15063) 或更新**；在 15254 上测试通过。
2. **Interop unlock**：安装包声明了受限能力（JIT 所需的 `codeGeneration`）。
3. **信任证书** `Venetium.cer`（与 Gecko for Windows 10 Mobile 同一签名者：装过 gecko-w10m 的手机已装好）。
4. 安装 `.appx`（Device Portal，或手机上的 appx 安装器）。新版本覆盖旧版本并保留用户数据。

## 反馈问题

菜单 → *Windows 10 Mobile* → *将日志复制到“图片”文件夹* 会把 `venetium.log` 及其前四次运行（`venetium-previous.log`、`venetium-previous-2.log`……）放进 `Pictures\Venetium logs`。默认日志只记录一次性或罕见事件（启动、错误、崩溃）；排查卡顿时在 *引擎开关（重启）* 中加 `--vw-diagnostics`：长任务、按线程的处理器占用、每 2 秒的内存、视频与着色器统计。排查后请移除：每一行都是一次对手机闪存的写入。

## 为什么不只是把 Venetium 装进 appx

Venetium 是桌面 Win32 程序。Windows 10 Mobile 应用没有子进程、没有窗口消息（`CreateWindow` 与 `PostMessage` 是空壳）、没有 Direct3D 9、没有 `shell32`，可执行内存需要 `codeGeneration` 能力。因此：

| 桌面版 Venetium | venetium-w10m |
|---|---|
| `chrome.exe` + `chrome.dll`，renderer、GPU、network、utility 进程 | `venetium_engine.dll` 装进 UWP 应用：**单进程**，`--single-process`，一切在线程上 |
| Chrome 的 Views 在 HWND 中 | 同样的 Views 在**一个无 HWND 的 Aura root** 上，画进应用的 `SwapChainPanel`；薄薄一层 XAML shell 负责面板、触摸、键盘与返回键 |
| ANGLE 走 Direct3D 9（Tegra） | ANGLE 走 **Direct3D 11**，含特性级别 9_3 |
| V8 JIT | 相同，可执行内存来自 `codeGeneration` 能力 |
| 沙箱、crashpad、安装器 | 不构建：应用容器即沙箱 |

移植设计笔记：[docs/PORTING-W10M.md](docs/PORTING-W10M.md)（自移植之初；[docs/BUILD-STATUS.md](docs/BUILD-STATUS.md) 是早期点亮阶段的日志）。

## 目录结构

```
engine/venetium_w10m/   引擎：Chromium 树中的 //venetium_w10m
  capi/                 venetium_w10m_capi.h -- shell 使用的 C 接口
  app/                  启动：命令行、呈现、路径
  chrome/               引擎里的 Chrome 界面：主 delegate、browser/renderer client、宿主、标签网格
  browser/              面板、窗口管理器、内存、hang watch
  renderer/             renderer client（编解码应答）
  common/               日志桥、User-Agent、延迟加载钩子、除法
app/VenetiumW10m/       UWP shell（纯代码 C++/WinRT XAML）
patches/series          应用到 Chromium 150.0.7871.222 的顺序：
                        Supermium 150、Venetium 的 ARM32 补丁、……
patches/w10m/           ……以及本移植自己的补丁
deps/ffmpeg/            FFmpeg 的 Windows ARM32 配置（生成）
args/w10m.gn            GN 参数
tools/                  构建步骤（build-all.sh 依次执行全部）
```

## 构建

在 x64 Windows 机器上，约需 45 GB 空闲空间：

| 工具 | 版本 |
|---|---|
| Visual Studio 2022 | 17.14（MSVC 14.44，最后一个带 ARM32 工具的版本），"MSVC v143 ARM build tools" |
| ARM32 ATL | VS 2022 的 ATL 组件，或 VS 2017 的 14.16 工具集（自动发现） |
| Windows SDK | 10.0.26100（头文件）与 10.0.22621（最后一个带 ARM32 库）；shell 可选 10.0.14393 |
| Python | 3.12（`VW_PYTHON`） |
| Git for Windows、Strawberry Perl、Node.js | 任意近期版本 |
| Rust | rustup；构建会安装 `nightly-2026-04-10`（Chromium 150 的固定版） |
| LLVM | 已安装 22.x（bindgen 只需 `libclang.dll` 与 x64 builtins） |

```bash
bash tools/build-all.sh
```

脚本会拉取 Chromium lite 源码包、Supermium 补丁、rt2 工具链与 Rust nightly（`tools/fetch-source.sh`），应用补丁序列（`tools/apply-patches.sh`），补足 gclient 钩子的产物（`tools/setup-tree.sh`），构建 clang builtins 与 ARM32 UWP Rust std，运行 GN 与 ninja，生成广告拦截列表（`tools/build-filters.sh`），最后打包并签名 appx（`tools/build-appx.sh`）。成品在 `app/VenetiumW10m/AppPackages/`。

签名默认使用 gecko-w10m 的证书（同一 Publisher，`CN=Computershik`）；`VW_PFX` 可指定其他证书。`tools/phone.py` 经 Device Portal 安装并取回日志。

**本分支注意**：`git push` 遇到 schannel 吊销检查失败（CRYPT_E_NO_REVOCATION_CHECK）时，用 `git -c http.sslBackend=openssl push` 绕过。

## 致谢

[Venetium](https://github.com/hamed7ir/venetium) 及其 rt2 工具链由 hamed7ir 开发，本移植应其请求而作；[Supermium](https://github.com/win32ss/supermium) 由 win32ss 开发；Chromium 由 The Chromium Authors 开发；Windows 10 Mobile 移植思路来自 [gecko-w10m](https://github.com/Computershik73/gecko-w10m)。
中文界面语言、中文输入法与弹窗屏幕适配由 [twjhurt](https://github.com/twjhurt) 贡献。

## 许可证

本仓库代码为 GPL-3.0（与 Venetium 相同；见 [LICENSE](LICENSE)）；对 Chromium 的补丁遵循 Chromium 的 BSD 许可证；Chromium 及其第三方组件保留各自许可。
