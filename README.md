# BZViewer · Windows x64 · V6.3 旋转与镜像、透明背景、自然排序和自动刷新

解压后双击 `BZViewer.exe` 或将照片拖入窗口。保留同目录 `codecs` 文件夹。直接打开看图程序不修改文件关联；`BZViewer-Setup.exe` 已内置 `BZViewer.exe` 与 `codecs/bzuhdr.exe`，可单独运行安装或更新，安装时按需选择注册（若同目录存在额外 `codecs` 组件也会一并复制）。静态看图默认 WARP，首次缩放或拖图时异步启用硬件渲染。`BZViewer-WARP.cmd` 固定软件渲染，`BZViewer-GPU.cmd` 直接请求硬件。媒体播放使用 Windows 系统媒体栈，可独立启用硬件视频解码。

V6.3 沿用原有设置。若新命令与旧版自定义按键冲突，保留旧绑定，新命令可从右键菜单使用或到 F1 重新绑定。请退出旧版后再运行新版。

## 快速上手

按 **Ctrl+,** 打开设置，**F1** 直达快捷键页。也可以点底栏 `…` 或右击画布，空窗右上角有设置按钮。工具栏悬停提示会跟随改键；窄窗会把部分动作收进更多菜单。只查看，不自动写回原图。

|用途|默认键位|
|---|---|
|打开与浏览|`Ctrl+O` 打开，`←` / `→` 上一张 / 下一张，`Home` / `End` 首张 / 末张，`F5` 重载并刷新目录，`S` 排序|
|旋转与镜像|`R` 顺时针 90°，`Shift+R` 逆时针 90°，`Ctrl+R` 旋转 180°，`H` 左右翻转，`V` 上下翻转，`U` 还原方向并适屏|
|透明图片|`G` 循环切换跟随主题 / 棋盘格 / 纯白 / 纯黑，右键 → 透明图片背景可直接选定|
|缩放|`−` / `+` 缩小 / 放大，`1` 原大，`0` 或空格适屏，`Z` 精确倍率|
|长图|`W` 适宽并从顶部开始，`PageUp` / `PageDown` 移动 90% 可视高度|
|信息与文件|`I` 只读信息，`Ctrl+C` 复制文件名，`Ctrl+Shift+C` 复制路径，`Ctrl+E` 在资源管理器中定位|
|动图和实况|`L` 暂停 / 继续动图或播放 / 停止实况，`[` / `]` 暂停并单步查看动图前后帧；视频结束恢复照片|
|窗口|`F11` 全屏，`Tab` 显隐底栏，`T` 置顶，`Ctrl+Q` 退出；退出全屏恢复原底栏状态|
|键盘操作|菜单键打开更多，`F6` 进入 / 退出按钮焦点，左右键移动，`Enter` 执行。`Esc` 优先退出按键录入、面板、按钮焦点、实况或全屏，最后才关闭主窗|

- **仅改变视图**：旋转、镜像作用于 EXIF 校正后的画面，不改写文件。镜像以当前屏幕方向为准，适屏、适宽、鸟瞰图和 JPEG 局部细节随视图变换。`0` 只适屏，`U` 同时还原方向。换图时重置，当前文件改名或重新加载时保留方向。实况视频本身不旋转。宽窗底栏有顺时针按钮，其他操作可右键 → 旋转与镜像。
- **透明背景**：仅画在图片范围内。`G` 或右键选择后即时保存，也可从设置 → 浏览 → 透明图片背景选择并保存。
- **改键**：点击命令或用上下键选中后按 Enter，按下新键。支持字母、数字、F1–F12、常用符号与导航键，以及 Ctrl / Shift 组合。冲突时提示占用命令，不覆盖原绑定。录入时 Delete 或 Backspace 清除，Esc 取消。设置入口 `Ctrl+,` 和空格适屏保留。主键盘 `+` / `−` 与小键盘加减共用默认动作。
- **设置**：浏览、鼠标、快捷键三页用 Tab 或左右键切换；滚轮、PgUp/PgDn、Home/End 浏览。浏览页默认开启首尾循环、鸟瞰图、隐藏底栏时提示倍率和动图自动播放；可反转滚轮方向，缩放步长默认 25%（另有 10% / 50%）。
- **保存**：点保存或 `Ctrl+S` 一次提交三页。恢复本页默认后仍需保存。取消或退出面板放弃未保存修改。排序选择即时保存。配置在 `%LOCALAPPDATA%\BZViewer\settings-v1.ini`，使用空格分隔的键值记录。关闭程序后将该文件改名可重置全部设置，改回原名即可还原。
- **精确倍率**：点击百分比回到原大（每个图像像素对应一个物理像素）；点相邻下拉箭头输入百分比或选 25 / 50 / 100 / 200 / 400%。数字框支持小数点、Ctrl+A、退格、Enter 和 Esc，不是完整文本编辑框。范围为 `min(1%, 适屏倍率)` 到 3200%，非法输入不改变画面。大图超出视口时可点按或拖动右下鸟瞰图，复用已有全图预览。倍率不代表细节已完成解码。
- **目录与错误恢复**：点 `3 / 5` 一类的目录序号，按名称或修改时间升降序，保持当前文件不变；名称使用 Windows 自然比较（`1.jpg`、`2.jpg`、`10.jpg`），修改时间相同时也按自然名称排序。数量包含扩展名符合但无法解码的文件，不是动图帧数。单图禁用前后切换。打不开时可重试、打开其他图片或跳到下一张。

- **目录自动刷新**：后台只监听当前目录，不递归监控子目录。约 200 ms 合并一次变化，刷新期间可用原列表翻页。重命名尽量跟随当前文件；外部覆盖后重新加载；删除当前图片后按排序选相邻项，删空后等待新图。拖拽、解码、打开面板时可能延后刷新。网络盘、断开重连、通知溢出或外部程序仍在写入时可能错过变化，`F5` 可重建监听、刷新列表并重载当前文件。

## 鼠标操作

按 `Ctrl+,` → **鼠标**，点击要改的操作，再点击目标动作或按 `Enter` 确认；`Esc` 返回而不选择。改好后点 **保存**。例如把普通滚轮改为「切换图片」，保留 Ctrl + 滚轮缩放，把 Shift + 滚轮改成「左右滚动」。即使改掉右键菜单，也可以用 `Ctrl+,` 回到设置。

|画布操作|默认动作|
|---|---|
|左键单击|无操作|
|左键双击、中键单击|分别切换原大 / 适屏|
|右键单击|右键菜单|
|侧键 1、侧键 2|上一张、下一张|
|滚轮、Ctrl + 滚轮、Shift + 滚轮|均为缩放图片，可分别指定|

- 以上 9 项独立设置。6 种按键手势各有 21 个选项，包括切图、缩放、全屏、最大化、显示信息、播放、关闭当前图片、退出和无操作。关闭当前图片回到空窗，不删除文件。
- 左键拖动固定平移。若左键单击和双击都指定了动作，单击需等系统双击时间结束，以免双击也触发单击。把双击设成「无操作」可让单击立即生效。
- 3 种滚轮组合各有 7 个选项：缩放图片、切换图片、上下滚动、左右滚动、上下翻屏、逐帧查看、无操作。滚动用于超出视口的图片，逐帧用于动图。Ctrl 与 Shift 同时按住时以 Ctrl 为准。面板内滚轮仍用于浏览列表。
- **居中基准**：适屏按底栏上方的可用画布居中，按 `Tab` 隐藏底栏则按整个客户区居中。长图适宽阅读从顶部开始。ICC 色彩转换按物理像素绘制，避免把 DIP 尺寸误当像素。

## 格式与依赖

|类别|路径和边界|
|---|---|
|JPG、JPEG、JPE、JFIF、PNG、BMP、ICO、TIF、TIFF|libjpeg-turbo / 系统 WIC，ICO 优先大尺寸，TIFF 仅首帧。|
|APNG、GIF、动态 WebP、AVIF / AVIFS|APNG 用 WIC 子帧合成，其他动图由 ImageMagick 合成。循环播放，帧延迟下限 20 ms；不保留有限循环次数。内存、帧数超限时可能只显示静态图或失败。|
|TGA、HEIC、HEIF、静态 WebP、AVIF|TGA 用 ImageMagick；其余优先 WIC，失败尝试便携解码器。HEIF 多图仅主图/首图。|
|相机 RAW|优先 WIC，再用 ImageMagick 内置 LibRaw 0.22.3。依赖机型、压缩和解码器版本，不是 RAW 显影编辑器，无头传感器字节流不适用。Foveon X3F 解码失败时尝试提取 SECi RGB 预览并标识。|
|SVG、EMF、WMF|RSVG 静态栅格化、Windows GDI+；不执行 SVG 脚本，不保证外部资源、字体或所有图元一致。|
|PSD / PSB|合成预览，不编辑图层；没有兼容合成数据或超大文件可能失败。|
|EPS、AI|**可选 Ghostscript**，首页面；只尝试 PDF 或 PostScript 兼容 AI，不支持全部 Illustrator 私有数据。|
|Radiance HDR、OpenEXR、增益图 JPEG|下述 HDR 路径。|

相机扩展名清单（用于打开和翻页，非逐机型保证）：RAW、CR2、CR3、CRW、NEF、NRW、ARW、SR2、SRF、SRW、DNG、RAF、RW2、ORF、PEF、PTX、RWL、3FR、DCR、KDC、ERF、MEF、MFW、MOS、MRW、X3F、IIQ、FFF。

**可选 EPS / AI 组件**：可使用系统 Program Files 下的 64 位 Ghostscript，或安装 7-Zip 后在便携版根目录运行 `./codecs.ps1 -Ghostscript`。脚本从上游下载 Ghostscript 10.08.1、核对 SHA256，只解压运行文件及 COPYING，无需运行安装程序。撤销时关闭程序并移除 codecs 下的 gswin64c.exe、gsdll64.dll 和 COPYING。下载缓存位于 `%LOCALAPPDATA%\BZViewer\downloads`。Ghostscript 为 AGPLv3 组件，未包含在便携 ZIP；再次分发前需另行满足授权要求及对应源码义务。解码进程有资源限制但不是安全沙箱，请保持解码组件更新。

## HDR 与色彩

- 开启 Windows HDR 后，若窗口所在输出为 HDR10 且链路支持，使用 FP16 交换链和线性 scRGB。HDR/EXR 以线性 RGB 读入，SDR 下采用 ACES 风格色调映射；不自动解析任意 EXR 原色、分层通道或自定义摄影曝光。
- 带 MPF 的 JPEG 先显示 SDR 底图，HDR 模式下再调用独立的 `codecs/bzuhdr.exe`（libultrahdr 2.0.2）尝试恢复增益图。解码失败、超限或 JPEG 需要 WIC 旋转时保留 SDR。未覆盖 HEIC/AVIF 的 PQ、HLG 或增益图全链路。常规 WIC / JPEG 的 RGB ICC 尝试用 D2D 转 sRGB；不等于显示器 ICC 校准或专业软打样。

## 实况照片

- 同名配对如 `IMG_0001.HEIC` 和 `IMG_0001.MOV`，或 `photo.jpg` 和 `photo.mp4`。也尝试 M4V。依据文件名，不校验配对 ID；同名无关视频也会出现播放按钮。
- 尝试识别头部 MotionPhoto、MicroVideo、LivePhoto、MovingPhoto 或尾部 SEFT、LIVE_ 标记，再查找追加的 ftyp、moov 和 mdat。适用于部分常见封装，非所有厂商和机型；分离后改名、私有数据库、云端视频或加密封装不在范围内。源文件映射上限 512 MiB、视频 128 MiB；视频能否播放还取决于 Windows 媒体组件和 HEVC 等解码器。
- 动图预合成最多 500 帧，APNG 画布帧合计 128 MiB。外部进程单次输出上限 192 MiB、超时 20 秒、子进程内存限制 1.5 GiB，并非程序稳定占用。外部位图最长边一般 4096，浮点 3500；增益图 JPEG 限 3200 万像素。解码期间会有临时缓冲和系统缓存。

## 验证记录与复现

V6.3：`verify.py` 覆盖八种视图方向与逆向裁切、旧快捷键冲突、自然排序及刷新快照；`view63.py` 在临时目录中对照截图，检查旋转、镜像、鸟瞰图定位、透明背景、连续翻页、目录增删改名、同大小同修改时间覆盖及空目录恢复。测试使用独立配置，不写回用户图片。`tools/bench.py -n 5` 本机 150% DPI、预热一轮后各五次，进程启动到首帧 DWM 刷新完成中位数：6000×4000 JPEG 108.43 ms、3840×2160 PNG 128.71 ms；对应私有工作集 13.29 / 12.59 MiB。不是冷盘耗时或峰值内存，也不代表每台机器。

V6.2 在 Windows 150% 缩放下用 7 张样图（含 ICC JPEG / PNG、EXIF 旋转、小图、横图和竖图）测量底栏显示和隐藏时的实际绘制边界。默认、强制 WARP、直启 GPU 三种启动配置共 42 组，画布中心误差不超过 0.5 个物理像素。

格式回归包含 36 个文件（含格式别名、动图和合成实况），另有无效 TGA 拒绝测试。此前实拍样本验证中 HEIC、NEF、CR2、KDC 解码通过，Sigma SD9 X3F 为 567×378 预览。两张上游 Apple 增益图样本解出高于白点的线性值；HDR / EXR 测试高光为 3.0。6 组合成视频测试覆盖 JPG+MOV、JPG+MP4、HEIC+MOV、XMP 追加、SEFT 及 LIVE_ 尾标记，检查时钟推进及回到照片状态，不代表 6 个厂商真机。V6 新增目录与配置测试、窗口操作和截图检查（150% DPI），覆盖坏图、窄窗、倍率、鸟瞰图、改键冲突、重启和恢复默认。没有验收全部 DPI、音频或 HDR 屏幕实际输出。测试记录见发布包 `tests/`。

VS 2026 桌面 C++、Windows SDK、CMake 4.2+、Git、NASM、7-Zip。首次构建需联网；从源码根目录运行：

```powershell
./build.ps1
./tools/codecs.ps1 -Ghostscript
./build/Release/BZViewer.exe
# 回归需要 Python、Pillow 12.3、NumPy 和带 libx264 的 FFmpeg
python -m pip install 'Pillow>=12.3' numpy
python tools/verify.py
python -X utf8 tools/formats.py
python tools/smoke.py
# 仅在可见桌面下运行
python -X utf8 tools/controls.py
python -X utf8 tools/view63.py
# 通过 Windows SendInput 测试鼠标输入，组合滚轮另用 WM_MOUSEWHEEL；约 12 秒，期间请勿移动鼠标
python -X utf8 tools/mouse.py
python -X utf8 tools/center.py
python tools/handoff.py
python tools/bench.py -n 5 'D:\Photos\test.jpg'
```

`formats.py` 若检测到 `build/real/image.heic` 就额外跑 HEIC/HEIF 与配对测试。可取自 libheif 仓库 `examples/example.heic`。自备其他样本用 `build/Release/probe.exe 文件1 文件2`。测试样本不随包分发。`--trace` 标准输出为渲染统计；标准错误依次为动画帧数、帧号、有无视频、媒体状态、浮点、HDR、Present HRESULT、播放毫秒。状态测试允许 DXGI_STATUS_OCCLUDED，不计为上屏成功。

第三方声明见 NOTICE.txt、LICENSE.md、README.ijg、codecs/NOTICE.txt 和 codecs/licenses。This software is based in part on the work of the Independent JPEG Group. This product includes Gain Map technology under license by Adobe.


## 切换规则

- 静置、普通点击、翻页、窗口调整和全屏不触发 GPU。滚轮、加减号、原始比例等实际改变倍率，或按住左键拖动图片产生位移后，后台启动一次硬件设备。初始化时仍由 WARP 响应操作。成功接管后保持硬件模式直至退出；失败留在 WARP，本进程不重试。`FLUXENT_FORCE_WARP=1` 优先于 `BZ_DIRECT_GPU=1`。
- 首图使用临时解码缓冲，不为未来迁移保留整张像素副本。需要切换时从 WARP 逐层读取当前位图，按映射行距重新上传并恢复 ICC 和视口。硬件 EndDraw 和 Present 成功后替换原窗口画刷，不重开文件。切换期间有一次性读回和双设备开销。依赖固定版本 FluXent 的单窗口默认画刷路径，不开启 `FLUX_USE_COMPOSITION=1`。

## 原生 JPEG / WIC 路径与边界

- C++23 + FluXent 0.4.3 窗口、事件和设备；D2D/DirectWrite 自绘工具栏，D3D11 工作线程建纹理，UI 线程绑定和提交。首图解码并行于宿主，设备未就绪时由 UI 上传。
- libjpeg-turbo 3.2.2 + NASM SIMD。只读内存映射（不超过 512 MiB），顺序读提示，预读最多前 2 MiB，惰性 EXIF 方向判断，IDCT 缩放。高倍率按可见矩形加约 64 像素余量并对齐 MCU 裁切。按需生成二分 MIP 层，非三线性采样。旋转照片等回退 WIC，先物化已缩小的图像再旋转。大于 8 MiB 的 WIC 输出按 128 行读入同一缓冲，并非所有格式均能随机读块或常量内存解码。
- 仅对满足条件的基线 JPEG 检查完整 RST 序列、按整 MCU 行重置区间切条，最多 4 路，保留色度上下文，失败回退串行。没有对任意 Huffman 流做盲解；没有实现通用宏块流水线或 ECS 框架。算法验证覆盖 35 组完整结果及裁切内区，18 组触发多路。
- 首图或错误页提交后异步枚举目录，扫描期间合并导航输入，后续按快照定位，单前台 + 单低优先级预测任务。使用 `ReadDirectoryChangesW` 异步监听，过期目录扫描和解码结果不再发布。缓存键含路径、字节数、修改时间、可用时的文件变更时间、输出尺寸与视口。适屏/细节纹理 LRU 分别约 20/16 MiB，每层至多 12 项；复用一个 8 MiB 以内的像素缓冲，非通用对象池。预算不含活动纹理、MIP、系统解码器和驱动。输入最多 2.5 亿像素，单次输出限长边 8192 和约 2400 万像素，超限可能降采样或无法打开。
- 默认不写预览。仅在需要跨进程复用时，在 PowerShell 设置 `$env:BZ_DISK_CACHE='1'` 后启动。无 ICC 的普通 JPEG 预览按条件以 BGR24 明文写入 `%LOCALAPPDATA%\BZViewer\Preview-v2`；含 SSSE3 通道重排、标量回退、查表校验及临时文件替换。按最近访问时间近似裁剪至 64 MiB。关闭程序后可自行删除该目录；对私密照片请勿开启。不是完整文件指纹，不支持变更时间的文件系统如同时保留大小和修改时间，仍可能复用旧预览。


## 图标资源

当前采用 C2 中性灰叠片方案。`assets/bzviewer.ico` 用于程序和安装入口，`assets/bzviewer-file.ico` 用于图片文件关联；对应 PNG 为 1024 像素母版。安装注册时更新文件图标，已有图片内容缩略图仍由 Windows 提供。

生成图标（Windows，需 Pillow 和系统 Arial Bold 字体）：

```powershell
python tools/make_icons.py
cmake --build build --config Release --parallel --target BZViewer BZViewer-Setup
```

ICO 包含 16、20、24、32、48、64、128、256 像素版本；生成脚本同时输出 `build/icon_preview.png`，可检查深浅背景表现。
