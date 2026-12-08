# 更新日志

## 1.4.0 - 2026-12-08

### 界面

- 首次进入主界面和切换侧栏页面时，内容区短距离纵向滑入。切到上方页面时从上往下滑，切到下方页面时从下往上滑。
- 界面动画与列表滚动跟随显示器刷新节奏。Windows 使用 Skia + Direct3D 12，Linux 使用 Skia + Vulkan。Windows 默认使用双缓冲 VSync，可选用 VRR 呈现。Linux 默认使用 VSync，软件回退仍跟随窗口所在显示器。
- 下拉框以相同的时长平滑展开和收起，滚动条在最后一次滚动后保留 3 秒，指针停在滚动条上时继续显示。侧栏保留当前页的蓝色选中态。
- 队列、下拉列表和右键菜单的高光在选项间平缓移动。队列文件右键菜单打开时保持空选，悬停或用键盘定位后仅显示蓝色底色。

### 依赖

- 将 AOM 更新到官方 main 的固定提交 d05298bb，其余有稳定发行的依赖采用本次核对的最新版。

## 1.3.7 - 2026-11-13

### 用户预设

- 新增高、低两层 CLI 参数，可在预设 JSONC 中使用界面尚未展示的转换选项，并按指定优先级覆盖或补充界面参数。
- 加载旧预设时自动补齐缺项，将多余字段保留为不参与读取的注释；编辑保存继续保留注释和自定义 CLI 参数。

## 1.3.6 - 2026-11-13

### 更新日志界面

- 原生渲染标题、列表、强调、代码和链接，更新说明不再直接显示 Markdown 标记。
- 更新日志页仅展示最近 10 个版本，统一中英文回退与 Windows/Linux 展示规则；完整历史仍保留。

### 编码队列

- 移除元数据、写入运行日志、删除源文件及三项保留时间开关仅在当前会话生效，不再写入或从 JSONC 恢复；每次启动均默认关闭。
- 精简队列底部重复的日志与回收站提示，保留选项说明。

### 线程利用与批处理

- 尺寸与内存分析支持有界并行和取消，扫描、哈希及预检更及时响应停止请求。
- 在解码、缩放、准备和编码的安全边界动态分配线程额度，回收整数余数与队列尾部空闲份额，保持 auto 预留和手动线程预算。
- 普通图与 AVIF Grid 共用 CPU 和内存准入，混合队列无需等待整批类型切换，重名输出继续按原顺序处理。
- 改善像素转换、HDR 处理和视觉质量分析的预算内并行，贯通 WebP/AVIF 动画解码额度，并优化 Grid 尾波线程分配。

### 错误修复

- 完善预检整输入读取、PNG ICC 解压及动画线程工作区的内存预约；预约不足时安全重试、降低并发或明确拒绝。
- 修复 Grid 后续波次线程启动失败时可能重复编码已完成格的问题。

## 1.3.5 - 2026-11-11

### 功能增强与性能优化

#### 缩放与阶段计时

- 优化 Spline36 缩放，复用缓存并利用多线程，保持原有滤波算法与精度；内存受限时自动减少并发与缓存占用。
- 编码队列与右键转换窗口分别显示解码、缩放、准备、编码和写出耗时，并单列实际缩放线程数；CSV 同步记录，取消或失败也保留已发生耗时。

#### 编码队列

- CSV 与运行日志共用一个开关，方便统一管理。
- 输出重名时默认“追加序号”，使用 `(1)`、`(2)` 等后缀保留已有文件。
- 新增默认关闭的“删除源文件”：仅在单个输出成功写入后，将对应源文件移入回收站；回收失败则保留源文件。
- 双击队列图片，编码前打开源图，成功后打开实际输出。

#### 视觉质量分析

- 亮度、GMSD 与 MS-SSIM 分析统一使用 CPU，保留质量搜索及已有配置、预设兼容；界面继续支持图形加速与软件渲染。

#### 内存控制与参数提示

- 内存解除开关联动输入与缓冲保护，保留手动设置，解除状态仅在当前会话生效；默认保护阈值随物理内存容量调整。
- 统一视觉质量说明配色，明确尺寸“无限制”提示，精简色度采样说明。

#### 平台交付

- HMOS ARM64/API26 SDK 自本版起按正式交叉构建验收发行，保留编译、链接、导出、许可和归档校验；真机加载与执行未验证。

### 错误修复

- 修正缩放耗时混入解码及动画阶段计时重复累计的问题，使各阶段耗时更准确。
- 修正取消、失败重试后的计时状态更新，避免过期任务事件覆盖当前结果。
- 修复 Windows 源文件回收路径处理，并完善部分缩放与多层任务的内存预算估算。

## 1.3.4 - 2026-11-07

### 更新内容

- 改善 JXL 有损编码的色彩表现，修复高反差边缘出现的异常彩边。
- JXL 自动位深按所选图像的有效精度选择 10/12/16-bit，16-bit 源保持 16-bit，并保留显式位深设置。

### 平台交付

Windows/Linux 应用与 SDK 正式交付；HMOS ARM64/API26 SDK 为交叉构建预览，真机加载与执行未验证，详见包内 PREVIEW.txt。

## 1.3.3 - 2026-11-07

### Spline36 与统一尺寸设置

- 静态图、动画帧与保留的 SDR/HDR 双呈现统一使用 Spline36 进行实际尺寸调整，保留缩小抗混叠、透明边缘、高位深和 FP16 工作值。
- 提供自动、无限制、手动放大、手动缩小及固定尺寸模式，支持宽、高、长边、短边与比例；固定尺寸与比例互斥，等比居中补透明边或黑边。
- 兼容已有尺寸配置与预设；CLI 手动 AVIF 分层预缩放使用相同内核。

### 动画与 AVIF 分层

- GIF/APNG/WebP/AVIF 动画可输出动画 WebP，保留时序、循环和透明度；单帧使用静态编码。
- CLI 新增自动两层渐进和手动 2～4 层的尺寸、比例、颜色及透明通道质量控制；默认关闭，UI 不展示，普通单层 AVIF 仍为默认输出。

### 内存与编码更新

- 重写分阶段内存预测，解码后按实际像素、透明度和采样精化，减少大图误拒绝；改进有限预算任务预约，补充动画、分层保留数据与 CSV 诊断。
- 更新 AOM 至 3.15.3，为稳定版 libavif 1.4.2 回补逐层预缩放支持。

### 平台交付

- 应用、SDK 与源码同步版本，保持 C ABI v1 及既定平台优化和运行要求。
- Windows/Linux 应用与 SDK 正式交付；HMOS ARM64/API26 SDK 为交叉构建预览，真机加载与执行未验证，范围见包内 PREVIEW.txt。

## 1.3.2 - 本地候选

### 编码与缩放

- AVIF 新增自动两层渐进，CLI 支持 2～4 层及逐层分辨率、颜色质量和透明通道质量。
- 动画 WebP 保留帧时序、循环和透明度；统一使用 Lanczos-3 进行物理重采样。
- 统一自动、无限制、手动放大、手动缩小与固定尺寸模式，固定尺寸与比例输入互斥。

### 内存与依赖

- 重写分阶段内存预测，按实际像素平面和解码后的透明度精化，支持有限预算内独占精化与非阻塞预约调整。
- 为渐进层和动画累积数据计入保留状态，并提供模型版本、各阶段与预约诊断。
- 更新 AOM 至 3.15.3，并为稳定版 libavif 回补逐层预缩放支持。

## 1.3.1 - 2026-11-01

### 鸿蒙 SDK 预览

- 新增面向 HMOS ARM64/API26 的 CPU 图像编码 SDK 交叉构建预览，提供 PNG、JPEGli、WebP、AVIF、JPEG XL 内存编码。
- 沿用统一 C ABI v1、SDR/HDR 与 Gain Map 呈现策略、只读帧借用和资源生命周期契约，配套公共 C 头、CMake 与 C99/C++11/C++17 示例。
- 预览包记录实际交叉构建、目标程序与消费者链接、ELF/导出/原生运行库审计范围；真机加载和执行验证待匹配目标环境完成。

### 构建与发行

- Windows 应用与 SDK 统一使用 MSVC Release 优化构建并启用 LTO；Linux 应用与 SDK 使用 WSL Clang 23，HMOS 预览 SDK 使用同一工具链交叉构建。
- 保留各平台既有优化、运行库和 CPU 基线，提供 Windows/Linux 正式应用与 SDK、HMOS 预览 SDK、对应源码和 SHA-256 校验文件。
- 应用继续通过签名更新入口升级，SDK 由集成方按平台独立管理。

## 1.3.0 - 2026-10-31

### 内存管道与 C ABI SDK

- 新增统一 C ABI 图像帧处理库，C/C++ 项目通过同一套 C 头接入，内部使用 C++23。
- 接受调用方提交的 CPU 像素、引用计数 FFmpeg 软件帧、共享内存槽位，以及 Windows D3D11 资源。按所有权契约保活来源，支持只读借用、负 stride、裁切与明确的色彩元数据。
- Windows/Linux 分别实现本机 SPSC 共享内存；Linux 使用匿名 memfd、fd 传递、进程共享锁与 pidfd，不以普通磁盘文件模拟零输入复制。
- 内存编码及二进制 stdin/stdout 不生成输入快照或候选文件；显式最终文件 sink 才写输出。分别报告输入复制、转换和 GPU 搬运，不把普通管道、GPU 回读或编码器内部操作宣称为端到端零复制。

### SDR/HDR 呈现策略

- JXL/AVIF 仅为真实 SDR/HDR 两端保留 HDR 底图与反向 Gain Map；普通单层、零 HDR 提升与 HDR/HDR 配对输出所选单层，不因位深、显示提亮或来源标记凭空增加另一层。
- JPG HDR 保留例外：优先复用原 SDR，缺少时自动高光滚降生成 SDR 底图，再用 ISO Gain Map 保存 HDR。SDR-only 输入即使指定 `--jpeg-hdr hdr` 也正常输出 SDR，不制造 HDR。
- WebP 与 JPEG sdr 优先复用已有 SDR，否则自动高光滚降；PNG 保留所选 HDR/SDR 单层。文件和 C ABI 内存编码使用相同策略，不改变 ABI v1 或借用像素的只读契约。

### 编码队列

- Windows/Linux 均允许完成项再次导入，无需清空队列；未重新导入的完成项及结果保留，新图与重新导入项转为等待编码。
- 以规范化路径自动去重，按最后一次有效导入的位置追加；例如 `[C,A,C,B]` 保留 `[A,C,B]`，而不是按首次出现或全批字典序排列。
- 分离稳定任务身份、显示位置和本轮连续索引，隔离过期扫描与编码回调；导入处理中禁止抢先启动，编码或取消收尾期间仍不能导入。不改变全局预设和既有输出冲突策略。

### 发行与兼容

- 提供 Windows/Linux 独立动态 SDK 包，附 C 头、CMake、流工具、示例与 AGPL-3.0 及第三方许可；SDK 源码通过 Clang 21 构建验证。
- 开发主线采用 main，master 保留旧客户端的签名更新入口；应用与 SDK 分别下载和升级。
- 纳入固定的 1.2.6，沿用双呈现 Gain Map、独立静态主图、资源预算、DPI 与浮点 JXR HDR 修复。验证范围及平台条件见 SDK 文档与对应版本验收记录。

## 1.2.6 - 2026-10-30

### 修复与优化

- Windows 11 跨屏 DPI 切换使用系统建议的目标位置，保留显式客户区尺寸及旧系统兼容逻辑，避免旧显示器位置校正触发反复缩放；不通过锁定缩放倍数掩盖问题。
- 回移 Slint Windows 系统失效区域重绘修复，覆盖跨 DPI 和最小化恢复后的旧画面／空白风险；没有失效区域时仍使用局部重绘。
- 窗口尺寸仅保存逻辑像素，接受小于 100% 的合法正比例；无效比例安全回退，先限幅再取整。
- 更新 libheif 1.23.7、libaom 3.15.2、libjpeg-turbo 3.2.1、LibRaw 0.22.3、libarchive 3.8.10、libplacebo CPU 子集 7.387.0 与 Linux curl 8.23.0，固定源码、端口和补丁来源。
- HDR 主图与已有 SDR 的反向 Gain Map 策略不变。第三方查看器／截图链的自动选层与 tone-map 不由 AWJ 控制，不以调暗 HDR 或修改必要颜色标签补偿外部显示。
- 修复 Windows WIC/JXR 浮点 RGB 解码：16/32-bit 浮点源归一到现有 FP16 线性工作像素，不先经整数 UNORM 裁切高光和负值；浮点转换失败不再静默降级 SDR，不支持的色彩上下文明确报错。

- 工作集内存解锁与输入/缓冲区大小保护分离，保留手动预算并将真实解锁状态传入 Windows、Linux 及工作进程。会话解锁默认关闭且不写入预设。
- 按实际源画像、目标尺寸和同时存活阶段规划内存，区分 SDR/HDR JPEGli，补足 WebP/JXL 编码工作区，并为 PNG 高熵输出、Gain Map 双呈现和缩图保留对应成本。CSV 记录预算模式、来源、估算画像及源/目标尺寸，预检失败不再把预算漏填为零。
- 合法 ISO Gain Map 输入保留 HDR/SDR 两端。AVIF/JXL 重新编码 HDR 主图与可重建低端的增益图，JPEGli 使用原 SDR 端重新编码 SDR 主图与 HDR 增益图。不承载双呈现的 WebP/PNG 选择已有 SDR，只有缺少 SDR 端点时才做 HDR tone-map。
- HDR 底图与 SDR alternate 不再被无条件增亮或丢弃另一端，保留明确的 headroom 方向。重算的双呈现不宣称逐样本无损，未知 ICC 合成空间和损坏的功能性增益元数据仍明确拒绝。
- APNG 的独立默认静态图优先于动画。AVIF 根据已解析主图和序列 sample 的实际存储关联选择独立静态主图，保留纯动画；不能安全确认的关联明确报错，不以动画兜底。
- Windows 与 Linux 同步提供上述改进；定向验证范围及跨屏、第三方 HDR 显示等已知边界见 1.2.6 发布说明。

## 1.2.5 - 2026-10-24

### 界面修复

- 为队列表头右键菜单补齐与任务右键菜单一致的展开动画和选项背景过渡。
- 菜单展开完成后恢复首项键盘焦点，保留列勾选、Escape 关闭及两类菜单互斥。
- 恢复左上角版本号的点击行为：有可用更新时下载、验证并安装，没有更新时打开仓库 Releases，不再跳转到内置更新日志。
- Windows 与 Linux 同步修复，保留现有大小对比、独立列宽、列显隐和预设记忆功能；编解码器依赖与配置格式保持不变。

## 1.2.4 - 2026-10-24

### 编码队列

- 明确显示源文件大小，新增输出大小列，成功转换后可直接比较；未生成、跳过、失败或取消的任务不显示旧输出大小。
- 队列各列可独立拖动调整，分隔线只改变左侧列宽；最大化、缩小窗口或切换页面均保留当前列宽，溢出时通过底部滚动条同步查看表头和正文。
- 右键表头可勾选显示或隐藏序号、文件名、目录、源文件大小、输出大小、状态和输出或日志。支持全部隐藏后恢复，文字统一左对齐，超长内容在右侧显示省略号。
- 表头分隔线使用单个物理像素并对齐像素网格，高 DPI 下仍保持细线；深浅主题使用更柔和的独立配色，保留较宽的拖动命中区域。
- 移除列显隐菜单各选项的整行白色焦点边框，保留勾选框、鼠标操作、键盘切换和无障碍状态；修复深色模式下任务右键菜单仍使用白色背景的问题。

### 预设与配置

- 编码队列默认使用内置预设。用户切换后，将所选预设的文件身份写入 AWJ.jsonc，并在下次启动时恢复。
- 预设列表重排、语言切换或显示名修改不会错误切换队列预设；所选文件被删除或失效时回退内置默认，不加载配置指定的任意路径。
- Windows 与 Linux 同步上述队列和预设行为，编解码器依赖版本及预设文件 schema 保持不变。

## 1.2.3 - 2026-10-20

### 修复与优化

- 修复 HDR 转 SDR 基图的 IPT／PQ 运算次序。预计算 PQ 域色调曲线，以有界批处理替代逐像素感知色域初始化，并为合法同原色像素提供快路径，保留负值、超范围颜色和取消校验。
- HDR JPEG 根据实际 canonical 内容峰值生成显示 headroom，不再沿用线性格式的理论峰值；低亮度内容仍保持可序列化的正容量范围。
- JPG 的 auto 色度采样与 AVIF 对齐：保留源 420／422／444，RGB、RGBA 和未知源使用 444。JPG 灰度源 auto 使用三分量 444，显式 400 仍不支持。
- 采样下拉直接移除当前模式不支持的选项，不再显示灰色 400；恢复旧状态时归一化不支持的值，保持各格式独立设置。
- 修复 AVIF 400 用户预设可保存但不能重新加载的问题。

### 协议与发行

- Gain Map 仅保留 ISO 21496-1。删除旧 Adobe／Google／Apple Gain Map 解码兼容，并在计算库中关闭旧 XMP 解码回退；保留普通 XMP、EXIF、ICC 和 ISO 所需的 MPF。
- 继续使用固定版本 libultrahdr 作为内部 ISO 计算引擎，保留第三方许可；SDR 基图仍正确使用 sRGB／8-bit 标签。
- 新版本候选投放到 bin/版本号，保护用户手动管理的 bin/x64。候选与正式发布安全门禁分离，记录源码与产物指纹，版本清理前检查依赖引用并备份用户数据。
- 修复 Windows 隐藏配置及更新安全状态备份时的元数据读取错误。保留原文件的隐藏属性与写入时间，匹配的既有备份可幂等复用，冲突内容按哈希保留历史，不激活旧配置或合并安全状态。

## 1.2.2 - 2026-10-18

### 修复

- 修复 Windows 圆角区域内的文字在分数物理坐标上再次采样而模糊的问题，包括 150% 等缩放比例和部分 200% 布局。Slint/FemtoVG 圆角离屏层的纹理、裁剪路径和覆盖区同步对齐物理像素。
- 对齐前保留原逻辑裁剪矩形的物理边界，防止输出越过父图层缓存范围。字体、字号、字重、圆角和应用的高 DPI 感知方式保持不变。
- 修复原生高位深 AVIF 转 PNG 失败的问题。PNG 目标存储位深规范为 8/16-bit，10/12-bit 源图经现有像素转换器写入 16-bit PNG，不再请求 PNG 不支持的位深。
- 修复 Linux 原生路径在 libc++ 下遇到非 UTF-8 文件名字节时的异常，使已有的无损字节回退正常生效。

### 维护

- CMake 配置时重新应用幂等 Slint 补丁，避免 FetchContent 已缓存的源码因补丁脚本更新而漏打修复。补丁契约检查覆盖首次应用、重复应用及错误锚点拒绝。
- Windows 发行脚本的缓存白名单补齐圆角渲染文件；`-NoVcpkgInstall` 显式关闭配置阶段的 manifest 安装，避免已批准依赖因缓存 ABI 差异重新安装，并补充开关契约回归。
- 补齐 Clang/Linux 可选静态 C++ 运行库的版权及完整许可，统一纳入发行 NOTICE。
- 为固定版本 scnlib 4.0.1 补充 Linux/libc++ 迭代器兼容补丁，保留上游源码归档和原有 fast-float 补丁，不升级依赖版本。
- 补齐原生编解码模块的公共标准头，并由 CMake 单独选择 Linux 更新模块，修复 Clang/libc++ 的标准模块编译兼容性。
- 新增真实 Winit/FemtoVG 字形像素回归，对照直接绘制、矩形裁剪、圆角裁剪和嵌套圆角；覆盖中英文、分数位置及有父缓存和无父缓存的贴边内容，检查内部覆盖与原边界之外不出像。
- 修正界面回归中重复设置同一窗口常量缩放的覆盖缺口，各比例使用新窗口并断言实际缩放。正式界面组件截图运行原生事件循环，等待有效 GPU 帧，并检查字体、尺寸、比例、深浅主题与导航。
- 需要桌面和 OpenGL 的原生字形检查仅在显式启用时注册到 CTest。Slint 仍固定为 1.18.1，编解码器依赖版本不变，更新本地补丁锁定哈希。

### 验证说明

- Windows 原生字形检查覆盖 100%、125%、150%、200%；鸿蒙黑体和微软雅黑 UI 在 150%、200% 下完成正式界面组件深浅主题截图及导航检查，断言真实 Win32 窗口与 NativeOpenGL。
- 未加载 MacType 的原有实例仍可复现模糊，修复后的原生字形测试在 MacType 模块保持加载时通过。本次不要求关闭 MacType，不修改其配置或 Windows 全局缩放，也不宣称覆盖所有 MacType 配置。
- 自动检查使用进程级 Slint 内容缩放，不代表真实系统 DPI 切换或跨显示器移动已经验收。

## 1.2.1 - 2026-10-12

### 优化

- 统一目标像素转换阶段：AVIF、HEIF、JPG 和有损 WebP 优先保留原生 YUV；兼容布局直接复用，矩阵、位深、色度、HDR 与裁剪、旋转、镜像、缩放合并生成目标像素。AVIF、JPG 和有损 WebP 可直接编码 YUV，PNG、JXL 与无损 WebP 按需转换为 RGB。
- Grid 单元使用转换后的平面视图；删除旧的整图 RGBA 位深转换缓冲。保留色调映射的亮度分析、Gain Map 重建、动画合成和视觉搜索的参考图准备。
- Windows 转换核心完全放入 AWJ.com，可独立运行；AWJ.exe 保留界面、右键菜单与更新，主队列和右键转换均使用 COM 子进程。保留旧 EXE 命令转发、退出码与取消。
- 普通大图直接进入普通编码队列，删除按像素数延后的分支；Grid 保留单独调度。普通图片跳过无关的动画/Grid 探测。
- 自动线程数遵循进程 CPU 亲和性；单线程 AOM 关闭 row-mt，多线程保留。
- CLI 新增 `--cpu-affinity`，按逻辑 CPU 编号限定执行；auto 从允许的 CPU 数扣除桌面预留，显式 `--threads N` 使用完整预算，参数顺序不影响结果。
- FP16 读取使用逐值等价的位运算；普通 HDR 输出在目标像素阶段完成映射并支持取消，删除额外的整图 RGBA16 副本。
- 格式名称统一为 JPG，默认输出 8-bit YCbCr 4:2:0，保留 4:2:2、4:4:4 和 HDR Gain Map。按扫描行转换 RGB，减少整图缓冲；保留旧格式与参数别名。
- DX11 和 Linux Vulkan 指标按需加载，设备初始化结果在进程内复用；小图与关闭加速的转换跳过 GPU 初始化，搜索过程中 GPU 指标出错后，其余候选使用 CPU。
- CPU 视觉搜索复用参考图金字塔、统计量和候选缓冲；减少 GMSD 边界计算，将 HDR 固定矩阵移出像素循环，新增内存计入预算。
- WIC 工厂按需创建并按线程复用，保留 JXR；GUI 复用 OpenGL 检查结果，缺少可选图形功能时继续使用软件渲染和普通窗口。
- 大图内存预检支持 Gain Map JPEG 尺寸及旋转；计入压缩输入缓冲与编码块对齐；明确的普通 8-bit 4:2:0 JPEG 使用独立预留，HDR、透明与未知输入保留保守预算。尺寸未知的任务独占预算。

### 界面

- 侧栏缩至 147px，标题改为居中的 AWJ；参数页顶部统一为 16px，设置页按内容高度从顶部排列，剩余空间留在页面底部。
- 合并更新日志选项为默认勾选的“仅在更新后显示更新日志”，与日志页同步；保留总开关、版本记录和手动打开入口。
- 更新选项、检查按钮和提示保持同一行，提示省略溢出文字并提供悬停全文。
- 关于页改为仓库和 Q 群链接；替换深浅主题图标，使用原始 PNG 裁剪的深浅图标，标题栏小图标随应用主题，运行中的任务栏图标随 Windows 系统主题。
- 默认宽度调整为 1171px，最小宽度为 747px；命名按钮和格式/预设下拉框保持最小窗口下的固定宽度，六个复选框按最宽项等宽排列并按内容宽度换行。窗口底色、侧栏和原生标题栏同色，浅色底色稍加深；右侧恢复独立分组卡片与 8px 圆角，深色主题同步切换内容和控件配色。更新日志卡片的浅蓝色保持不变。

- 滚动区域固定圆角裁切，右、下侧内层描边由原生窗口边框覆盖；关于说明文字与可点击链接分开显示。Windows 连续缩放时按当前客户区尺寸立即更新绘制。

### 维护

- 重构中英文 README，开发与验证命令移入贡献指南，清理过时文档和个人路径。
- 退役旧更新清单和密钥环兼容入口，保留当前归档更新、验签、防重放与事务恢复。1.0.12 及更早版本需手动升级。

## 1.2.0 - 2026-10-07

- 自动识别 JPEG、AVIF、HEIC/HEIF 的受支持 Gain Map，在线性光空间重建增强图像；无 Gain Map 时正常转换，损坏或不支持的增益图明确报错。
- JPEG 自动区分 SDR 与 HDR。SDR 使用普通 JPEGli；HDR 使用线性 FP16 生成 Gain Map，由 JPEGli 分别编码 8-bit SDR 主图和多通道增益图，再封装为 ISO 21496-1 / MPF HDR JPEG。CLI 提供 `--jpeg-hdr auto|sdr|hdr`，界面和右键固定 auto。HDR JPEG 不支持视觉质量搜索，q100 不声明无损。
- GIF、APNG、WebP 和 AVIF 序列转 AVIF 时自动保留动画，合成完整画布后顺序编码，保留 VFR、循环和透明。UI、预设和右键默认自动；动画 tune（auto/ssim/psnr）及最大关键帧间隔（默认 0 自动）仅在 CLI 提供；多帧不强制静态 IQ 或 Grid。
- AVIF YUV + auto 对齐 avifenc：保留源 420/422/444，灰度及灰度加 alpha 使用 400，RGB/RGBA 和未知源使用 444；新增 AVIF 400 强制灰度选项，保留 alpha；无损和 444 不会自动改为 Identity。
- Windows 正常和兼容右键菜单移除强制顶部/底部位置，重新安装时清除旧 Position，采用 Explorer 普通排序。
- 新增 libultrahdr 2.0.2；升级 libaom 至 3.15.1、libheif 至 1.23.6、libpng 至 1.6.59、Slint 至 1.18.1，并锁定完整 revision、源码及本地补丁哈希。每个 AWJ 新版本重新审核当时最新稳定版，历史构建使用对应锁定记录。
- 修正空 PNG chunk 的 CRC 计算；依赖归档更新采用新提取时间，避免旧对象混入升级后的编解码器。HDR 色调映射增加逐行取消检查。

## 1.1.0 - 2026-09-29

- 参数页内置默认也显示禁用的右键菜单安装/移除按钮。右键菜单预设采用与内置默认相同的常用参数、资源限制、格式高级选项结构；右键菜单选项与格式高级选项同级，只在可用预设中显示。调整首行标签与控件垂直居中、分组间距和顶部留白。
- AVIF 仅保留 AOM，因此隐藏“编码器”行；速度默认值直接显示 5。点击额外添加 `.png` 后缀时保存该选项：已安装的右键菜单自动同步，未安装时不注入；失败恢复原选项。
- Windows 右键菜单预设及已注入的用户预设保留视觉质量、线程、内存等设置，并在右键命令中应用相应资源限制；用户预设的菜单选项随预设保存。Linux 保留相应预设字段，但不启用 Windows 菜单注册。

- Studio 参数页统一使用预设下拉框：内置默认、右键菜单、普通用户预设依次排列。右键菜单作为不可删除的特殊预设，名称固定、简介可编辑；保存时写入菜单配置并同步已安装菜单。队列仍仅使用普通预设。
- 队列的六个命名按钮在最窄窗口保持单行和原有宽度；右键菜单操作靠左、预设操作靠右，窄窗口将预设操作移至下一行，常用参数排在其后。
- 参数设置的灰色说明最多显示四行，过长内容在末行省略；保存按钮使用蓝色，删除、移除菜单和清空队列按钮使用红色。
- 更新成功且新版本通过启动健康检查、事务提交后，清空 Windows `%LOCALAPPDATA%\AWJimage` 的全部旧更新内容；普通启动、失败和回滚均不清理。字体下拉列表的鼠标悬停不再牵动滚动位置；设置页宽布局将较小的“检查更新”按钮移至“更新后显示更新日志”右侧。
- 升级至 Slint 1.18.0，收束版本补丁并精简未使用的运行时功能；保留 software、FemtoVG、accessibility，以及 PNG/JPEG/SVG 资源加载。
- 原生拖放使用结构化文件路径。Linux 的导入、队列去重、输出命名、冲突处理和 CLI 保留原生路径字节，支持空格、换行和非 UTF-8 文件名；文件选择器、目录打开和字体枚举改为 argv 进程调用。
- Windows 开始转换直接构建编码输入，避免复制完整界面队列；100k 项开发样本的私有内存峰值减少约 50.6 MiB。配置原子写入失败时先关闭文件句柄再清理临时文件。
- 设置页补充手动检查更新，检查期间禁用重复操作。清理旧 v1 界面缓存字段，保留 v2 防重放和 keyring 状态；预设迁移覆盖旧 optional 数组格式、非法类型拒绝及重复保存幂等。
- 新生成的稳定版 v2 archive manifest 仅保留当前目标；预发布还保留最新 stable 声明及其撤销状态。旧客户端兼容入口、签名验证和归档安全校验保持不变。
- Windows Release 最低 CPU 要求为 AVX2，Linux 为 x86-64-v3；统一启用 IPO/LTO，工具链不支持时拒绝静默降级。编码色彩、HDR、色度、Grid 和无损路径语义不变。

## 1.0.15 - 2026-09-18

- 修复 Studio 首页队列「开始转换」必崩的闪退：开始编码前的队列重置用空花括号清空日志，`slint::SharedString` 的 `operator=(const char*)` 重载会把空花括号当成空指针并调用 `strlen(nullptr)`，界面进程随即以 0xC0000005（读地址 0）退出。清空统一改走新增的 `awj::studio::clear_shared_string`，并加入回归测试；1.0.13 起的所有版本都受该问题影响，与输入格式无关。
- 自动检查更新的最短间隔由 7 天缩短为 12 小时；手动检查与切换渠道仍不受该间隔限制，未来时间戳依旧按不可信处理并立即检查。

## 1.0.14 - 2026-09-17

- 活动标题栏与左侧导航同色；队列拖入提示补齐圆角。“JPG无损转换”移除右侧提示，兼容性菜单说明明确自动请求提权，无需管理员启动 AWJ。
- 菜单设置页直接显示安装、移除和保存操作；兼容模式可双向切换，系统级残留也会触发重建。普通用户菜单操作不再显示提权提示遮罩，修复机器菜单恢复快照的权限识别。

- 累计包含 1.0.13，新增的原生 HEIC/HEIF 解码、百分比缩放、JXL JPEG 无损转换及更新入口修复分别记录于下方独立条目。
- Windows 设置在 WIC 兜底上方增加默认关闭的“兼容性右键菜单（需要管理员权限）”。未安装菜单时只保存选择，下次注入时应用；已安装时立即迁移。默认模式保留当前用户共享树，兼容模式采用静态 SubCommands 与 64 位机器 CommandStore，用户预设仍由原用户管理。
- 提权仅在明确菜单操作时运行；辅助进程校验 IPC 对端身份，只处理固定机器项，拒绝用户可写的机器恢复快照。菜单迁移使用管理员保护的机器快照和独立用户日志，持久化提交记录协调配置恢复；失败或取消保持原菜单和选项，等待期间阻止重复操作。
- 统一拖放提示的半透明蓝色；队列详情在正常松开后打开，拖动排序后的释放不误开详情。修复 Linux 队列事件绑定、失败过滤原始行映射及列宽拖动坐标，保持表头与内容同步。
- 队列路径去重使用集合并复用扫描结果，列表和集合插入保持异常安全；Linux 按大小写敏感路径判重。普通图按典型估算规划并发，并在实际调度时按累计内存准入回填；超预算图片在解码前拒绝，同输出路径保持串行。
- 编码中关闭窗口先确认。Windows 检查强制终止结果，失败保留窗口；Linux 请求取消并等待任务清理后退出。将 Windows Studio 的配置、队列、导入、菜单、更新及执行代码拆分到对应模块。

## 1.0.13 - 2026-09-16

- “手动尺寸”新增 1～100% 的等比缩小，可与最大宽、高、长边、短边共同取最严格缩放比例；参数贯通 Studio、菜单参数、用户预设和 `--scale-percent` CLI。实际需要缩放时会阻止 AVIF 无损直通及 JPEG→JXL 无损转封装，避免绕过尺寸要求。
- 新增原生 HEIC/HEIF 解码：固定 libheif 1.23.4 + libde265 1.1.2，并裁剪为仅 HEVC 解码后端、无编码器/动态插件。解码保留源 4:2:0/4:2:2/4:4:4 标识、位深、NCLX/CICP、全/限范围、HDR/ICC、alpha 与容器变换；WIC 仍作为其他格式的 Windows 回退。
- JXL 参数新增默认开启的“JPG转换走无损”。符合条件的 JPEG 直接交给 libjxl 做 JPEG bitstream transcode；不满足条件或转封装失败时回退现有像素编码和质量映射。该选项贯通 Studio、菜单参数、预设和 CLI。
- 调整 Studio：队列六个复选框按当前语言的最小等宽宽度排列并保持固定间距，窗口变宽不再拉大间隔；参数页在“保存预设”旁增加“删除预设”，内置默认及任务运行期间禁用。
- Windows classic shell 菜单保持 HKCU-only、无需提权的共享树/事务回滚架构，补齐扩展名、目录、预设和参数同步；历史 HKLM 菜单只检测并提示，程序明确拒绝机器级修改。预设原子写入对 Windows 短暂共享冲突增加有限重试，保持原有恢复日志语义。
- 版本统一从根目录 `VERSION` 生成，新增 `--version`；更新器优先读取无版本后缀的 `update-keyring.json` / `update-archive.json`，仅在新地址缺失时成对回退旧入口，验签失败、损坏或防重放失败均不降级。
- Windows 队列状态、耗时和日志事件改为单行更新，任务 ID 与执行序号使用索引定位并增量维护计数；失败筛选使用真实模型视图，保留原任务的选择、详情和拖放映射。完整日志共享存储，清空队列释放旧模型，字体和更新历史按需加载。
- 修复 HEIC 10/12 位解码值存入 16 位像素缓冲时未归一化导致的亮度错误、无 alpha 图片的 PNG 输出失败，以及容器变换后 EXIF 方向再次旋转的问题；限制 tile 与 codec 线程预算的叠乘，并在像素复制阶段响应取消。

## 1.0.12 - 2026-09-11

- 修复 Slint 窗口焦点切换中的可重入借用冲突：焦点回调前释放内部借用，覆盖窗口激活、失焦和关闭路径，并加入能在未修复版本复现崩溃的回归检查。
- 按队列、普通参数、菜单参数、设置和预设编辑拆分 Studio，复用格式能力与参数表单。JPGLI 渐进模式强制哈夫曼优化并隐藏无效选项；菜单参数与预设右键转换固定使用普通质量和自动资源预算，预设原始值保持不变。
- 修复队列详情遮挡、点击穿透及关闭后的滚动恢复；统一六个选项、模板按钮和下拉框对齐，最低宽度调整为 820。深色主题改为中性灰；右键转换进度条固定左端。输入、输出和队列拖放按实际目标反馈，Windows 按 DPI 转换坐标，输出多项拒绝且保留 COPY 行为。
- Shell 注册升级为 v4：HKCU 下逐扩展与目录入口、两个固定共享树槽位、完整值和子项校验、父项最后切换及失败恢复。移除泛化 image 入口；普通安装和移除无需提权。历史 HKLM 清理独立于正常安装，限内置白名单且由用户主动触发。
- 用户预设名称唯一，拒绝磁盘重名及覆盖冲突；支持确认删除、改名恢复和最多 10 个右键预设子菜单，每个包含五种格式。已安装菜单随参数、预设和程序路径变更自动同步。
- AVIF 收缩为 libavif/AOM 与自动 AOM Grid，删除 SVT、Zen 和 Rust bridge；CLI 兼容 auto/aom，对已移除编码器和专属选项明确报错。修复宽图被自动缩小及 Grid 解码尺寸上限问题，保留尺寸、采样、HDR CICP 与 alpha 语义。
- 根据有效并发重分配每图线程；依据大图、混合尺寸、Grid 与 8/16-bit 噪声实测收紧 AVIF/PNG 内存估算，过低预算在解码前拒绝任务。
- PNG 新增逐行 RGB 有效精度量化：q100 不量化，q1–99 保持 8/16-bit 存储位深，16-bit 最低 10 位，alpha 保持原精度；独立记录逐通道 sBIT，覆盖读写、端点、变换与取消。质量映射和样本指标见 docs/png-quality-1.0.12.md，PNG 不启用视觉质量搜索。

## 1.0.11 - 2026-09-05

- prerelease：Windows Explorer 外部文件/文件夹拖放改为原生 OLE `IDropTarget` + `CF_HDROP`，并把文件选择、文件夹选择、Explorer 拖放与命令行入口统一到同一 C++ import pipeline；同时按职责拆分 Slint 组件/主题与 C++ 的导入、路径选择和平台桥接，保持队列去重、排序、碰撞与编码语义一致。
- Studio 的视觉质量提示改为“建议留空”：留空时继续由普通质量参数直接控制；若确实需要启用视觉质量搜索，建议从 50 左右开始，并明确 GMSD / MS-SSIM 的反复编码搜索会显著增加耗时；visual_quality 的 1–100 范围、默认空值、搜索算法和编码行为均未改变。
- 规范化 Windows classic shell 右键菜单为 HKCU-only、无需提权的静态级联注册，统一 vendor-qualified 命令与菜单顺序、perceived-type fallback、旧 schema/可选命令清理、事务回滚和 drift 验证；最终级联采用在当前 Windows Shell 实机验证可工作的 `ExtendedSubCommandsKey` REG_SZ shared-tree pointer 兼容布局，并保留其与当前 Microsoft Learn 文档布局存在差异的兼容性说明。
- embedded CHANGELOG 生成改为 UTF-8-safe 的分块字面量，避免 MSVC C2026 超长字符串，同时验证中英文嵌入内容可逐字节重建，并覆盖多字节 UTF-8 落在分块边界附近的情况。
- 修复 1.0.9→1.0.10 Windows 自动更新在 health-check 阶段错误依赖可变 `pending_update_version` 缓存而触发安全回滚的问题。新二进制的 readiness 现在绑定 helper 已验证的目标版本与当前 build version；签名 keyring/manifest、资产与成员哈希、transaction/session、30 秒 event、3 秒 stay-alive 和 rollback 安全门槛保持不变。1.0.11 仍为 prerelease，并保持现有 updater 兼容下限以允许已部署的 1.0.9/1.0.10 直接选择更新。
- 本版本发行验证继续遵守安全边界：未执行 F6、截图、截屏、capture 或 raw-WGC 功能测试；Directory Opus 不属于本轮验收范围。

## 1.0.10 - 2026-09-01

- prerelease：重做 Studio 悬浮提示与输出格式选择交互，避免 tooltip 生命周期反复触发重绘；队列输出顺序统一为 AVIF、AVIF.png、WebP、JXL、JPGLI、PNG，并通过显式 UI→后端格式映射保持既有格式索引兼容。参数设置加入 PNG，PNG 保持固定无损语义；队列操作按钮在单行/双行布局下保持等宽，并补充视觉质量推荐值 50 等界面文案调整。
- 回移 Slint/Winit AccessKit 组件生命周期保护：窗口组件已经销毁时，accessibility tree rebuild 不再强制解包已不存在的 component，而返回空 TreeUpdate，修复已定位的 Windows FAST_FAIL_FATAL_APP_EXIT 崩溃路径。受任务安全约束，本版本未执行 F6 或任何截屏功能测试。
- 修复 FP16/scRGB 16-bit 输入经 AOM 编码 AVIF 时 applied bit depth 的回归，确保该路径按预期使用 12-bit，并增加对应回归测试。

## 1.0.9 - 2026-08-30

- prerelease：修复 7z 自动更新对合法目录 entry 的误判。更新器现在只跳过由签名 manifest 文件路径必然隐含的安全目录，同时继续拒绝额外目录、路径穿越、链接、特殊成员、重复成员和未签名文件；补充真实目录 entry 的通过/拒绝回归测试，恢复旧归档（包括 1.0.8）的兼容提取。
- 固定 Windows 发行归档为严格扁平的 4 文件结构：`AWJ.exe`、`AWJ.com`、`LICENSE`、`NOTICE.txt`；包内不再携带 `.sha256`、`BUILD_INFO.txt`、`THIRD_PARTY_NOTICES.txt` 或 `THIRD_PARTY_LICENSES/`。归档及成员的大小/SHA-256 继续由签名 v2 manifest 绑定。
- `NOTICE.txt` 统一收纳构建信息、第三方 notices 和发行所需的第三方完整许可证文本；Linux 归档同步改为严格扁平的 `AWJ`、`LICENSE`、`NOTICE.txt` 三文件结构，并在打包脚本中加入精确成员校验。

## 1.0.8 - 2026-08-30

- prerelease：AVIF 新增显式颜色表示模式：默认 `yuv` 始终使用非 Identity matrix；`source` 按源图的 YUV/RGB Identity 表示跟随；`rgb` 强制 RGB(A)/GBR(A) Identity + 4:4:4，并在自动编码器模式下选择 AOM。CLI、预设、Studio 与编码诊断保持一致。
- AVIF 可选追加 `.png` 形成完整 `.avif.png` 文件名，实际内容仍为 AVIF；碰撞编号、同目录 `-converted` 命名和 Studio worker manifest 都将双后缀作为整体处理。
- 修正 AVIF 无损颜色语义和码流直通判定：符合条件的 YUV 420/422/444 AVIF 可保持原始码流；YUV 不再因 q100/4:4:4 隐式切换 Identity，BT.2020 源的无效/未知 matrix 回退为 BT.2020 NCL，其余回退为 BT.709。
- Studio 参数页新增 AVIF 颜色表示与 `.avif.png` 兼容选项；预设保存/加载新增字段，队列拖放和多目标扫描统一为确定性排序，并补强队列右键操作、失败筛选与 prerelease 更新日志标记。

## 1.0.7 - 2026-08-24

- prerelease：功能与 1.0.6 完全一致，仅用于 1.0.6→1.0.7 的归档自动更新测试；普通用户请继续下载 1.0.6。

## 1.0.6 - 2026-08-24

- prerelease：更新器新增双 root 授权的 release keyring、key ID、签名 `issued_at` / `expires_at`、撤销标志和最多 180 天有效期。v1、v2 与 keyring 的 sequence 和原始 SHA-256 通过跨进程锁及原子状态文件持久化；回退、同 sequence 篡改或状态损坏均 fail-closed，helper 会再次验证 keyring 与 v2 清单。
- 预设兼容加载历史的 `[null]` / `[整数]` `visual_quality` 写法，并在下次保存时写成正确标量；参数页和队列可再次预览 `测试.jsonc`。CLI 新增 `--list-presets`，动态列出同目录有效预设及无效文件原因。
- Windows CLI 新增 `--stdin-wgc-rgba16f <宽>x<高>`，可从管道读取一帧精确长度的 `DXGI_FORMAT_R16G16B16A16_FLOAT` 线性 scRGB；输入会以安全临时文件走原有 HDR 路径，短/长帧、无尺寸或未知裸 RAW 均拒绝。
- Windows 11 风格圆角应用图标；队列三个文件时间选项移到“写入运行日志”后，窄窗口自动换行。更新日志恢复正常向下滚动；设置页自动更新三项横向排列。
- 修复左侧“发现新版本”悬浮卡片：改为不透明、裁切受控的紧凑提示，完整发布说明仍在更新日志页，长摘要不再穿透卡片或遮挡导航。
- 发布工具链固定签名 keyring/v2 manifest 的 LF 原始字节，修复单条旧 manifest 续签时的 PowerShell 数组处理；`AWJ_Linux.7z` 改由原生 Linux 打包并验证可执行位，Windows 端只复核其内容和哈希。

## 1.0.5 - 2026-08-24

- prerelease：功能与 1.0.4 完全相同。本版本仅提供 1.0.3→1.0.5 的 Windows 自动更新桥接测试所需裸 `AWJ.exe` / `AWJ.com`；普通用户请下载 1.0.4 的归档资产。

## 1.0.4 - 2026-08-21

- prerelease：修复更新日志卡片正文被固定高度裁切、相互覆盖的问题；页面直接嵌入并显示从最早版本开始的完整历史，英语界面对尚未翻译的旧条目保留中文原文。左栏标题仍居中，版本号和上方线段组合改为向左偏移 16 px。
- 编码队列现在独立选择 AVIF、WebP、JXL、JPGLI 或 PNG 及用户预设，并在开始时快照整批任务；普通队列默认 AVIF、保留元数据且不保留 Windows 创建/修改/访问时间。参数页的格式只切换正在编辑的五组参数，默认内置参数不会写入根配置。
- 输入和输出路径接受一对完整双引号包住的路径；Slint 原生拖放同时接受文件和目录，输入不受文件/目录下拉框限制，输出拒绝多个目标。队列右键菜单不再改变详情选择。
- 参数页新增可执行文件同目录 `preset/*.jsonc` 用户预设：支持五种格式的完整参数、Unicode 安全文件名、严格 schema 校验、缺失字段默认回退，以及带名称和多行简介的全窗口浮层保存。
- `AWJ.jsonc` 改为白名单保存设置、右键菜单参数和更新安全状态；普通队列、路径、窗口和普通参数不再持久化。视觉质量未达标时兜底输出默认开启；AVIF 默认 speed 改为 5，空 speed 会恢复该默认值。
- Windows CLI 增加创建/修改/访问时间保留选项；成功提交输出后才尝试写回时间，失败只记录警告而不丢弃有效图片。Linux CLI 不显示也拒绝这些参数。
- HDR→SDR 改用 libplacebo 的 CPU-only spline 色调映射与 perceptual gamut mapping；PQ、HLG 和 FP16 scRGB 按明确 HDR 语义处理，目标为 100-nit BT.709/sRGB SDR，并保留非色彩元数据。
- 更新器采用签名的 v2 归档清单：Windows/Linux 下载 `AWJ_Win.7z` / `AWJ_Linux.7z`，逐成员验证大小与 SHA-256，严格拒绝路径穿越、链接、额外成员和解压炸弹；Windows 与可写 Linux 安装目录均进行原子替换、健康检查和回滚。
- 更新 Slint、vcpkg baseline 与发布锁定依赖；新增 libplacebo CPU-only overlay、libarchive 7z 提取和相应第三方通知。

## 1.0.3 - 2026-08-19

- prerelease：修正 Windows 更新请求中当前用户代理配置的生命周期，手动代理和 PAC/自动代理解析结果在整个请求期间保持有效；没有可用代理发现时继续安全回退到直连。
- prerelease：修正更新渠道切换后的焦点状态，焦点环保持与下拉框同宽并使用统一的蓝色样式，不再残留黑色边框。

## 1.0.2 - 2026-08-10

- prerelease：自动代理（WPAD/PAC）解析不可用时回退到 WinHTTP 默认路由，避免没有 WPAD 的直连环境被错误拒绝；手动代理仍优先生效。
- prerelease：Windows 更新请求现在读取当前用户的手动代理、PAC 和自动检测配置；无法读取用户配置时保留 WinHTTP 默认代理，不把代理地址写入日志。
- prerelease：更新渠道在自动检查期间保持下拉框焦点但禁止交互，检查结束后焦点不再跳到“显示更新日志”复选框，不会出现黑色焦点边框。
- prerelease：修正 Windows 更新 staging 位于 LocalAppData、安装目录位于其他卷时的跨卷替换；先复制到安装目录同卷临时文件再原子替换，保留失败回滚语义。
- prerelease：修正发布脚本续签已有 manifest 时的版本数组解析，确保后续 sequence/版本校验不会把字段说明误当作版本号。
- prerelease：将全部测试可执行文件隔离到 `bin/x64/tests/<配置>`，避免跨平台构建和发布清理互相覆盖测试产物。
- prerelease：更新日志页改为展示签名 manifest 中按版本排序的完整发布历史；移除手动检查入口，更新检查继续由程序自动触发。
- prerelease：更新日志页改为内嵌中英文大版本历史，并与已验签 manifest 条目合并；删除说明文字和空状态提示。
- prerelease：将最近一次已验签的 manifest 原文与签名随现有配置原子保存，启动时重新验签恢复历史，未到下一次自动检查间隔时也能离线查看完整日志。

## 1.0.1 - 2026-08-09

- 新增签名自动更新基础设施。客户端只接受内置 Ed25519 公钥验证通过的静态 `update-manifest.json`，签名覆盖确定性 UTF-8 原始字节；manifest 使用递增 sequence 防重放，版本严格按三段整数比较，并按 stable / prerelease 渠道过滤。
- Studio 左侧新增可点击版本号、持久红点和与队列/参数/设置同级的更新日志页；设置页可选择更新渠道、隐藏日志页与悬停摘要，并查看自动检查状态和上次成功时间。查看日志、切换页面、重启或检查失败都不会清除红点。
- Windows 使用 WinHTTP 在线程中执行有限超时、响应大小上限和主机白名单检查；资产下载前重新获取并验签 manifest，随后核对声明大小和 SHA-256。编码任务运行时拒绝更新，安装目录不可写时不申请提权并回到 Release 页面。
- Windows 自更新 helper 从父进程句柄推导安装目录，只能替换同目录 `AWJ.exe` / `AWJ.com`。它在 staging 中备份、写事务日志、替换两个文件并启动新版；健康检查未发信号、进程提前退出或任一步失败时终止新版并恢复整组旧文件，下次启动也能发现未完成事务并运行恢复 helper。
- `AWJ.jsonc` 更新字段和常规 Studio 设置统一由 UI 线程提交；Windows 写入改为同目录临时文件、`FlushFileBuffers` 和原子替换，避免定时保存与更新线程相互覆盖。整数配置扩为 64 位，消除 Unix 时间戳的 2038 年溢出。
- 修正 AVIF q100 / visual-quality 100、CICP 和 clamped grid 的帮助与文档，使其与 source-aware auto 色度、HDR 元数据优先级和较小边缘 cell 的实际实现一致；benchmark 的版本目录、标题和 profile 改为从 `VERSION` 派生。
- 修正 Windows/Linux 公开构建与打包说明，发行归档纳入 `LICENSE`、`THIRD_PARTY_NOTICES.txt` 和 `BUILD_INFO.txt` 并要求校验清单；补充可移植 Linux preset 和维护者 wrapper 预设的边界说明。
- 修正 `zenravif 0.1.3` 的 AGPL-3.0-only / 商业双许可证声明，并把更新器新增的 libsodium、nlohmann JSON 纳入第三方通知。发布脚本现在要求中英文 changelog、确定性 manifest、显式 sequence、签名 seed 与匹配的内置公钥。

## 1.0.0 - 2026-07-30

- Studio 新增中文/English 即时切换，翻译随 Slint 资源编入可执行文件，不依赖 gettext、`.mo` 或额外运行时文件；配置保存界面语言，切换后无需重启。
- 修正参数页布局：标签、输入框与下拉框按行垂直居中；彩色结论与详细说明在窄窗口自动换行，不再相互覆盖；两段彩色文字只保留 4 px 间距，设置页约束为视口宽度，避免为阅读说明文字横向滚动。
- 补齐 Clang/MSVC 模块依赖声明，并让 Windows 宏定义对所有 Windows 编译器生效；删除 LibRaw 内嵌数组的恒假空指针判断，严格 Windows Release 构建可通过。
- 审查崩溃处理器的异常对象生命周期，在 catch 作用域内立即记录 `what()`，不再把异常对象内部指针带出作用域。
- 修正 benchmark 对 0.10.5 以来 `--chroma auto` 的过期假设：现在按 `summary.csv` 的源色度校验 420/422/444 映射，并在中英文文档中明确 AWJ 使用 source-aware auto、ffmpeg 严格对照固定使用 420。
- vcpkg builtin baseline 更新到 2026-07-30 的 `c1d80d9c`。libavif `v1.4.2`、Slint `v1.17.1` 与 `zenravif 0.1.3` 已是最新稳定版，Jpegli 和 `svt-av1-hdr` 的固定提交分别等于当前上游 `main`；Rust 锁文件同步到 Rust 1.95 可用的最新传递依赖，并把 `Cargo.lock` 纳入 CMake 依赖，确保锁文件变化会真实重建 zenravif 静态库。没有为了追逐版本号改用未发布的 libavif/Slint 开发分支。
- 修正 `svt-av1-hdr` 当前上游 `noise_generation.c` 的重复 Cr 赋值：配置阶段把第二个目标恢复为 Cb，并在上游源码变化导致修正无法验证时直接停止配置，消除 GCC `-Wsequence-point` 与胶片颗粒色度缩放点未初始化问题。

- 新增崩溃留痕：`wmain` 最先安装 `std::set_terminate` 与 `SetUnhandledExceptionFilter`，异常逃逸时向 exe 同目录（不可写则退到 `%LOCALAPPDATA%`）的 `AWJ-crash.log` 追加一行阶段、异常码与 `what()`。处理函数只用 Win32 原语、不分配内存，日志路径在进程健康时预先解析；SEH 过滤器返回 `EXCEPTION_CONTINUE_SEARCH`，Windows 错误报告的 minidump 照旧生成。Studio 与右键转换窗口两条 GUI 入口进 catch-all，异常返回退出码 3 而不是静默 abort。此前从资源管理器启动时进程会无提示消失，只在系统里留下 `0xC0000409` / `FAST_FAIL_FATAL_APP_EXIT(7)`。
- 队列监控与编码监控两个 worker 线程体包进 catch-all。此前 `try` 只包住 `std::jthread` 的构造，仅能接住"创建线程失败"，线程体内部（管道拼接、事件解析等分配点）逃出的异常会直接 `std::terminate`。错误处理不跨线程写 Slint 属性：带锁清理状态并终止仍在运行的子进程，界面提示走 `post_to_ui`。
- Studio 关窗回调补上异常护栏。该回调在事件循环内执行且会经 `capture_studio_config` 分配三十余个字符串，异常会穿回 Rust 侧 `panic="abort"` 的栈帧；现在无论配置保存成功与否都放行关窗。
- 修复两处句柄判断错误：`CreateFileW`（右键队列写入）与 `CreateMailslotW`（leader 建通道）失败返回 `INVALID_HANDLE_VALUE`，而 `unique_ptr::operator bool` 只与 `nullptr` 比较，失败被当成成功——前者对无效句柄发起 I/O，后者让 leader 持废句柄静默收不到任何输入。新增 `adopt_win32_handle` 统一归一化。
- 自动内存上限改为 `min(总内存 80%, 当前可用 50%)`，修正此前两个系数写反的问题；同步更新 CLI `--memory-limit` 帮助与 README。回归测试从 1 条断言扩到 4 条，覆盖可用内存偏紧、机器空闲与两个单项回退分支。
- 移除设置页的"右键编码预设"下拉及其全部支撑代码（属性、`changed` 处理、callback、两对 capture/apply、两个预设应用函数、两处回调注册与配置读写）。配置按 key 查找、忽略多余键，旧配置里残留的 `menu_*_preset_index` 不会报错。
- `src/ui/main.cpp` 剩余的 C 风格 `std::fprintf` 输出改为 `std::println`，与 CLI、config、pipeline 既有风格一致。

## 0.10.5 - 2026-07-25

- Studio 主参数页恢复右侧彩色说明，移除主页面的“预设”和“大图优先”选择；右键菜单预设和 CLI `--large-image-priority` 保持可用。Studio 的大图自动链固定为 `zenrav1e` 优先、失败后回退 `grid`。
- AVIF `--chroma auto` 现在保留 YUV 源的 420/422/444，RGB/RGBA 转为 YUV 444，灰度或未知源使用 420。解析后的采样会在编码器选择前传入，避免 422/444 源图误走 SVT 的 420-only 路径；显式 SVT 仍只接受 420。
- 参数说明按真实资源规则更新：自动线程在 >=12、5-11、2-4 逻辑线程时分别预留 4、2、1 个线程；自动内存上限为总内存 50% 与当前可用内存 80% 的较小值，缺少任一数据时使用另一项。
- 修正 AVIF AOM 直接编码路径的 auto chroma 回退与源格式映射，并补充 YUV422、YUV444、RGB、RGBA 和无源元数据的回归覆盖。
- 依赖基线更新到当前 vcpkg registry；libyuv 升至 1951、libavif 升至 v1.4.2，并刷新静态 SVT AV1 HDR 源。AOM 3.14.1、dav1d 1.5.4、Jpegli 和 Slint 1.17.1 已确认处于当前上游版本。

## 0.10.4 - 2026-07-21

- Windows Release 改为静态链接 Slint；vcpkg baseline 更新，AOM 升级至 3.14.1、dav1d 升级至 1.5.4，并以项目内 overlay 固定 AOM、dav1d 和 libyuv 的构建输入。
- AVIF 自动 bit-depth 至少使用 10-bit，保留 10/12-bit 源图精度；`auto` chroma 固定为 YUV 420，只有显式 422/444 才改变采样。非不透明 alpha 自动保留并随请求质量编码，不再强制整图 q100/444；源图 CICP PC/full 与 TV/limited range 默认保持。
- `summary.csv` 增加 AVIF RGB->YUV、AddImage、Finish 和输出复制耗时；基准脚本校验当前默认 AVIF 参数，并将旧 q80/8-bit 历史数据与当前协议分开。
- 参数页移除右侧问号提示，导航已选项不再显示额外边框；键盘导航和可访问角色保持不变。
- `bin/` 改为仅本地构建/打包输出，不再进入 Git 历史；正式二进制继续通过 GitHub Release 归档提供。

## 0.10.3 - 2026-07-15

- 不调整编码器功能或参数语义：quality、speed、色度、位深、透明 AVIF AOM 整图无损、dav1d 优先解码与自动回退保持 0.10.2 行为；自动线程预算和“超过 12 张时每图单编码线程”规则保持不变。
- 新增可重复 Windows Release benchmark：固定输入指纹、AOM/q80/speed6/420/8-bit、电源方案和构建/commit，每组预热 1 次、测量 5 次，报告墙钟/CPU/P95/峰值内存/吞吐量/版本/依赖版本及 decode/prepare/encode/write 阶段耗时；读取峰值工作集前刷新 .NET `Process` 缓存，避免长批次复用首次采样值。
- 0.10.3 按 CLI-only 约定完成 1/4/12/13/613 张、透明与不透明矩阵；613 张中位墙钟 162.660 s、P95 166.395 s、进程 CPU 中位 1381.844 s、峰值工作集中位 2807.7 MiB、吞吐 3.769 img/s、encode 占 97.0%。编码路径未改，因此不把更快观测归因于 UI 改动，不触发 ETW/perf，也未实施无证据的 AOM 微优化。
- 完善 SoftComboBox、SoftButton、左侧导航、帮助提示和队列右键菜单的 Tab 焦点、清晰焦点环、Enter/Space、方向键、Home/End、Esc，以及可访问角色、名称、状态与默认动作。
- 字体下拉框继续最多显示 10 行，保留滚轮和滚动条，不恢复搜索或手动输入；参数页改为常用参数、资源限制、格式高级选项分组，危险警告常驻，其余长说明移入帮助提示。
- 统一导航青色与操作蓝色的层级，压平队列重复边框并扩大列表空间；无窗口 component smoke 覆盖 820×560、100%/150%/200% scale、长文件名/字体名、深浅色、页面切换与键盘操作。
- 队列新增待处理、处理中、成功、失败计数、仅看失败、重试失败项和选中项详情；详情显示完整错误、输入/输出路径、编码器、线程数及四阶段耗时，避免表格省略关键信息。
- Studio CLI worker 协议新增版本化 `DETAIL` 记录；新增纯 CLI Windows smoke，验证成功/失败 manifest、普通命名事件取消返回 130、Job Object 强制终止和进程清理，不启动 Studio 或 UI Automation。
- 修复测试对 MSVC 间接模块可见性、Windows 路径字符类型、WIC/JXR 和 AWJ RAW 平台能力的隐式假设。Windows MSVC Release 31/31、Linux GCC 16.1 Release 16/16 通过；Linux ELF 同时验证 `-O3`、LTO、`x86-64-v3` 和静态 `libstdc++`/`libgcc`。
- 发布 GitHub Release `0.10.3`：`AWJ_Linux.7z` 只含 Linux `AWJ`，`AWJ_Win.7z` 只含 `AWJ.exe` 与 `AWJ.com`。两包均用单线程、最高级别 LZMA2（`-m0=lzma2 -mx=9 -mmt=1 -mf=off`）打包并通过 `7z t`；归档 SHA-256 见 README 与 `RELEASE_NOTES_0.10.3.md`。

## 0.10.2 - 2026-07-13

- 修复 Windows 进程 ID 获取的无限递归，解决 Studio 和右键转码在编码后表现为卡住、速度异常慢的问题；未更改编码 speed 参数、默认值或映射。
- 修正队列的线程预算与并发规划，保留现有自动线程限制：硬件线程数 >=12 时预留 4 线程、5..11 时预留 2 线程、2..4 时预留 1 线程、单线程仍使用 1 线程；编码器线程数与 CPU 并发上限的乘积严格等于总预算，图片数超过 12 时每张图片固定单编码线程并发执行，内存并发限制独立生效。
- Studio 主队列恢复为独立 worker 进程；“强制终止”现在会立即终止活动进程树，而普通取消仍使用合作式取消。
- 需要保留透明通道的 AVIF 固定走 AOM 整图无损：颜色与 alpha 都使用 q100/4:4:4，并保持用户 speed 不变；`alpha=off` 仍按请求质量有损编码，`zenrav1e` 因无法保证逐字节无损而不再接收透明输入。AVIF 解码优先使用 dav1d，dav1d 不可用或解码失败时自动回退 AOM。
- `summary.csv` 新增 `awj_version` 列；日志在旧文件合法时追加，发现无效 UTF-8、格式错误或截断内容时清空重建，并通过跨进程锁避免多个右键转码进程互相覆盖。
- 队列 manifest 改为版本化二进制格式，并补充路径、文件大小、记录数量和输出覆盖等输入边界校验。
- 单个损坏或无法探测尺寸的输入现在只记录为该项失败，不再中止其余 AVIF 批处理任务。
- 右键多选在 Slint 初始化前完成合并，由固定等待 650 ms 改为初始收集窗口加消息静默窗口，并在关闭通道前锁定发送端、最终排空队列，避免末尾请求漏转；Windows 编码 worker 恢复普通调度优先级，避免在系统有其他负载时被长期饿住。
- 主界面与右键窗口统一为固定顶部表头和连续列表，进行中的项目立即显示“正在转码”；完成、失败和运行行不再因不可拖动而整体淡化，右键窗口在高 DPI 下会连同标题栏和边框约束到当前工作区。
- 1000 万像素以上、仍处于 AOM 普通单图范围内的图片继续放在尾部阶段，避免单张大图的内存估算压低整个小图队列并发；总批次超过 12 张时，普通、延后和大图阶段仍全部使用每图单编码线程，不修改 quality、speed 或内存上限。
- 更新 vcpkg baseline、TIFF 4.7.2、Slint 1.17.1 与 Rust 传递依赖；固定 libavif 1.4.2、AOM 3.13.3、dav1d 1.5.3 及当前编码器构建 pin。

## 0.10.1 - 2026-07-11

- 修复 AVIF grid 的非整数倍尺寸：右列和底行使用实际剩余尺寸，输出保持原始宽高；奇数尺寸自动回退 4:4:4，显式不兼容的 4:2:0/4:2:2 会明确报错。
- 动图和多图容器统一只转换合成后的第一帧，包括 WebP、GIF、APNG、JXL、TIFF、AVIF sequence、WIC 多帧和 JPEG MPF；不能可靠提取时直接报错，不保留其余帧。
- 右键菜单移除视觉质量，仅保留固定编码质量预设；精简右键转换窗口，文件名居中、目录以较小字号显示在下方，并合并冗余状态列。
- Windows Explorer 对多选图片/文件夹分别发起的右键进程会在启动期合并到一个窗口和同一转换队列，不再为每个选中项保留独立 AWJ 进程。
- 右键转换窗口新增“强制终止”；本体与右键窗口点击右上角关闭时会先立即终止全部活动任务，再关闭界面。
- Studio 新增已安装字体下拉选择，首项可恢复系统默认；Windows 将 `ui_font_family` 写入 `AWJ.jsonc`。
- Linux GCC Release 启用静态 `zenrav1e`，Nautilus/Thunar 对齐五种格式及其质量、位深、速度、尺寸限制和格式专属菜单参数；WIC/JXR 等 Windows 专属功能仍不提供。

## 0.10.0 - 2026-07-10

0.10.0 是一次把 Linux/Vulkan 首版并入主线、统一 Windows/Linux 共用 core，并落地超大图自动处理链路的版本。

- 合并 Linux GCC/Vulkan 构建到主线：`linux-gcc-x64-debug` / `linux-gcc-x64-release` 预设可用；Linux 只生成单个 ELF `AWJ`，不生成 `AWJ.com`。
- Linux Release 默认使用 GCC 16 side-by-side、`-O3`、IPO/LTO、`-march=x86-64-v3`，并静态链接 `libstdc++` / `libgcc`，降低跨发行版运行时依赖。
- Linux visual_quality GPU 指标路径改为 Vulkan compute；失败、小图或资源不足时自动回退 CPU，日志记录 `vulkan-session` / `cpu-fallback`。
- Linux 不启用、不展示 WIC 兜底；JXR/WIC/`AWJ.com`/Windows 注册表 shell 仍仅限 Windows。Linux 提供用户级 Nautilus Scripts 与 Thunar UCA 右键入口。
- 超过 AOM 单图上限后自动走大图链路：默认 `zenrav1e` 优先并回退 `grid`，参数页可改为 `grid` 优先；两条路径都失败或触达内存/输入上限时明确报错。
- Studio 大图页保留状态展示，并可对单项强制指定 `zenrav1e` / `grid`；手动强制路径不会静默改路。
- 新增会话内“解除 20 GiB 输入/运行时上限”（UI 设置页 / `--unlock-max-input-file-bytes`），默认关闭、红字警告 OOM 风险，且不写入 `AWJ.jsonc`。
- 参数设置页编码参数保持“本次运行内有效、不写入 jsonc”的策略；主题/模板/菜单参数等既有持久化项不变。
- 补强 grid 失败诊断：不可整除且需要 padding 时，明确提示当前版本未启用安全裁切，并建议改用可整除尺寸、experimental clamped padding 或 `zenrav1e`（边长 <= 65536）。
- Windows 与 Linux 共用 core/pipeline/codecs；平台差异仅保留 Win32 shell、WIC/JXR、D3D11、`AWJ.com` 与 Linux Vulkan/POSIX 入口。
- 同步中英文 README / 迁移文档，并提交 Linux Release `AWJ` 产物。

## 0.9.1 - 2026-07-06

0.9.1 是一次以 Windows 右键菜单转换体验、菜单参数持久化、图片边长限制和 HDR 色彩修正为核心的小版本更新。

- 右键菜单转换改为由 `AWJ.exe` 启动轻量 Slint 队列窗口，多选图片会进入同一个队列，不再为每个文件打开独立窗口或命令行窗口。
- 右键转换窗口适配深色模式和高 DPI，队列条目使用圆角卡片，进度条从左到右显示，长文件名自动省略，完成后可按菜单参数自动关闭。
- 右键菜单参数迁移到左侧“菜单参数”页，支持安装右键菜单、移除右键菜单、保存参数，并在注册表菜单与当前版本/参数不一致时提示移除旧菜单。
- 右键菜单预设独立于 Studio 参数页持久化保存，AVIF、WebP、JXL、JPGLI、PNG 均可分别配置菜单参数；PNG 仍只影响右键菜单/CLI 输出，不重新加入 Studio 输出格式下拉。
- 新增图片边长限制：支持自动、无限制和手动模式；手动模式可同时设置最大宽、高、长边和短边，并按最严格限制缩放。
- 新增 `suffix-number` 输出重名策略，按 `name(1)`、`name(2)` 递增，避免重复编码时出现 `name(1)(1)` 一类文件名。
- 修复右键单文件 WebP 输入识别/解码路径，优先使用 native WebP 解码，允许 WIC 作为兜底解码器。
- 改进 JXR/WIC scRGB HDR 解码到 BT.2020 + PQ 16-bit 的色彩路径，但 WebP、PNG、JPGLI 的 HDR 输出仍为异常/不可靠场景。
- 重要提醒：如果源图是 HDR，请不要选择 WebP、PNG 或 JPGLI 作为目标格式；HDR 源图建议优先使用 AVIF 或 JXL。
- 修复窗口底部下拉框向下展开空间不足时显示不全的问题，仅在空间不足时改为向上展开。
- AVIF 大图模式阈值改为真实单图编码上限：AOM/libaom 允许 65536 边和 `2^30` 像素内继续普通编码，`svt-av1-hdr` 标记为 16384×8704 上限；1000 万像素以上但未超限的图片只延后到普通队列尾部。
- Studio 主页队列改用新版 Slint `DragArea`/`DropArea`，未开始项目可直接拖动排序；同时修复“下移”排序插回原位的问题。
- 保留普通 AVIF 的单任务多线程编码路径，大图阈值调整不会把 1000 万像素级图片强制切到 grid/大图 worker。

## 0.9.0 - 2026-07-04

0.9.0 是一次以编码器 preset/speed 语义修正、Studio 输出格式行为调整和 JXL JPEG 无损转封装为核心的版本更新。

- 修正默认质量策略：AVIF 默认 q70，JXL 默认 q85，WebP 默认 speed4，AVIF/JXL 默认 speed6。
- 调整 JXL speed 到 effort 的映射为 `speed0 => effort10`、`speed6 => effort4`、`speed10 => effort1`，覆盖 libjxl 当前 effort 1..10 范围。
- 明确 AOM/AVIF 默认路径：不设置不存在的 `--good`，保留 libavif/AOM 自身默认编码逻辑；AVIF auto 文案同步为默认 AOM。
- 显式选择 SVT-AV1-HDR 编码 AVIF 时，对 lossless/q100、需要保留 alpha、显式 444/422 和 >10-bit 等不支持场景直接报错，避免隐式降级。
- JXL 对 JPEG 输入默认优先使用 JPEG bitstream 无损转封装；遇到 strip metadata 或色彩/HDR 元数据冲突时回退普通 JXL 有损编码。
- Studio 输出格式下拉移除 PNG，PNG 保留 CLI 与右键菜单支持；Studio 的 speed 输入仅对 AVIF/WebP/JXL 显示和传入。
- JPEGli 关闭伪 speed 支持：Studio 不展示 speed，CLI 显式传入 `--speed` 时直接报错。
- 修复 Studio 切换输出格式时质量值跨格式污染的问题：各格式在本次运行内独立记忆质量，重启后恢复内置默认值。

## 0.8.5 - 2026-06-18

0.8.5 是一次以 AVIF/JXR 位深兼容、默认质量策略调整和深层编码性能优化为核心的版本更新。

- 修复 JXR 等 16-bit 源图输出 AVIF 时直接失败的问题；继承源图位深超过当前 AVIF 编码器上限时，现在限制到编码器支持的最高输出位深，用户显式请求不支持位深仍会明确报错。
- 调整默认质量：AVIF 默认 q70，JXL 默认 q85，WebP 与 JPGLI 默认值保持不变。
- 优化 AVIF 10/12-bit 编码准备路径，取消 AWJ 侧 8-bit 到高位深 RGB 临时扩展，交由 libavif 官方 RGB/YUV depth rescale 处理。
- 并行化 AVIF Grid tile 准备，并通过可重复 CMake patch 为保守 still color grid 场景启用 libavif tile 编码并行。
- 改进超大图队列调度，在内存预算、线程预算和输出路径冲突约束下允许不同输出路径并行处理。
- 细化编码线程资源规划，按 AOM/zenrav1e、SVT-AV1-HDR、JXL 和其他编码器分别设置默认线程上限。
- 更新 FetchContent 依赖到当前可用上游版本，并在 Release BUILD_INFO 中记录对应 pin。

## 0.8.2 - 2026-06-09

0.8.2 是一次以 Studio 队列行为修复、窗口状态记忆和默认常量统一管理为核心的小版本更新。

- 修复 Studio 队列中已编码图片不能删除的问题；清空队列现在会清理全部普通队列和大图队列条目。
- 增强未清理队列时的再次编码行为：已完成、已跳过或正在锁定输出的条目不会被重新编码，只有待编码、失败和已取消的条目会进入下一次运行。
- Studio `AWJ.jsonc` 新增 `window_width` / `window_height`，关闭窗口时会刷新当前窗口大小，下次启动按上次尺寸恢复。
- 将编码默认值、metadata 上限、JXL/WebP 缓冲区、输出临时文件重试和 visual_quality 评分常量集中迁移到 `src/core/encoding_defaults.ixx`；Studio UI 运行时常量独立放入 `src/ui/studio_defaults.ixx`。
- 参数页仅居中“大图处理”下拉框文本，其他下拉框保持原有对齐。
- Studio 字体仍优先使用系统已安装的鸿蒙黑体 / HarmonyOS Sans SC；建议用户安装鸿蒙黑体以获得最佳中文界面显示。
- 更新版本到 0.8.2，并保持 Release 输出为 `AWJ.exe`、`AWJ.com` 及对应 `.sha256` 校验文件。

## 0.8.1 - 2026-06-09

0.8.1 是一次以多路径性能优化、Studio 运行时配置持久化和系统字体回退为核心的小版本更新。

- 优化 native 后端文件复制缓冲、WebP/JXL 编码输出缓冲预估，以及 visual_quality 搜索候选解码路径，减少重复 metadata 拷贝和候选指标开销。
- Studio 新增同目录 `AWJ.jsonc` 运行时配置；启动时先使用程序内默认值，再由 `AWJ.jsonc` 覆盖，用户修改过的设置会自动写入对应配置项。
- Studio 不再嵌入字体文件，默认优先使用系统已安装的鸿蒙黑体 / HarmonyOS Sans SC，未安装时回退微软雅黑等系统字体；建议用户安装鸿蒙黑体以获得最佳界面显示。
- 更新版本到 0.8.1，并保持 Release 输出为 `AWJ.exe`、`AWJ.com` 及对应 `.sha256` 校验文件。

## 0.8.0 - 2026-06-09

0.8.0 是一次以 JPGLI 高级编码选项、BMP/JXR native codec、Visual Quality GPU 指标优化和四文件发布清理为核心的版本更新。

- JPGLI 新增 progressive level、Huffman 优化和 XYB 相关配置；CLI、Studio、config 校验、summary 和回归测试同步支持。
- 新增 BMP 与 JXR native codec 注册、WIC 解码路径和对应 codec 测试，扩展输入格式覆盖范围。
- 优化 Visual Quality GPU 指标链路，改进 downsample、luma、GMSD 与 MS-SSIM shader 的计算稳定性和诊断输出。
- 改进 Studio 交互和任务状态展示，补充格式、质量、视觉质量、取消和内存限制相关提示。
- Release 构建清理规则收敛为 `AWJ.exe`、`AWJ.com` 及两个 `.sha256` 文件；测试可执行文件改输出到独立 tests 目录，避免污染发布目录。
- 清理旧设计文档残留，并补充本轮严格审查记录。

## 0.7.3 - 2026-06-07

0.7.3 新增 JPGLI/Jpegli native codec 路径，并同步 Studio/CLI 入口、诊断和文档。

- 新增 `AWJ_ENABLE_JPEGLI` CMake 选项，默认拉取并静态链接 google/jpegli 的 `jpegli-static`。
- CLI 新增 `--format jpgli` / `--format jpegli`，Studio 格式下拉新增 `JPGLI`；输出扩展名默认保持 `.jpg`，但 UI、命令、summary 和日志均显示 `JPGLI` / `jpegli`。
- 新增 `JpegliImageEncoder` 与 `JpegliImageDecoder`，支持 encode/decode、`decode_memory`、质量与速度映射，以及 ICC/EXIF/XMP metadata 保留/剥离。
- JPEG 兼容输入优先尝试 Jpegli decoder，失败后回退 libjpeg-turbo/WIC。
- `summary.csv` 新增显式 `encoder_id` 列，并保留旧 `encoder_selected` 列；JPGLI 输出记录 `format=JPGLI`、`encoder_id=jpegli`。
- 改进 Studio JPGLI 相关默认质量、固定 8-bit 位深、拖拽队列提示和任务列表格式显示。
- 补充 JPGLI codec、config、decoder registry、native pipeline、资源规划和 summary 安全回归测试。

## 0.7.2 - 2026-06-05

0.7.2 修复部分终端中 `AWJ.com --help`、`AWJ --help` 无输出的问题。

- `AWJ.com` 不再只把当前标准输出句柄继承给 GUI subsystem 的 `AWJ.exe`，改为通过 stdout/stderr pipe 捕获子进程输出后写回当前终端。
- 保留 `AWJ.com` 的等待和退出码透传语义，`--help` 返回 0，未知参数返回非 0。
- `AWJ.exe` 仍保持 Windows GUI subsystem，双击启动 Studio 不弹出命令行窗口。

## 0.7.1 - 2026-06-05

0.7.1 修复双击启动 `AWJ.exe` 时短暂弹出命令行窗口的问题，并保留命令行入口的等待、输出和退出码语义。

- 将 `AWJ.exe` 改为 Windows GUI subsystem，双击无参数启动 Studio 时不再创建命令行窗口。
- 新增 `AWJ.com` console shim；命令行输入 `AWJ ...` 时由 shim 转发到同目录 `AWJ.exe`，等待结束并透传 stdout/stderr 与退出码。
- Studio 内部 worker 仍自举 `AWJ.exe`，不依赖 `AWJ.com`，取消、强制终止和 Job Object 隔离语义保持不变。
- 更新构建脚本、CLI smoke 脚本、README、迁移文档和帮助文本，说明 GUI 主程序与 console shim 的分工。

## 0.7.0 - 2026-06-04

0.7.0 是一次以单一 `AWJ.exe` 发布物、Studio 自举 worker 和 CLI/Studio 合体体验为核心的版本更新。重点是取消 Studio 对独立命令行可执行文件的依赖，让 UI、命令行与内部编码 worker 都收敛到同一个可执行文件。

- 合并 CLI 与 Studio 发布目标，Release/Debug 日常构建只生成 `AWJ.exe`，不再生成旧 CLI/Studio 双可执行发布物。
- 新增统一入口：无参数启动 Studio UI，带 CLI 参数时进入 headless 转换路径，`AWJ.exe --help` 显示命令行帮助并保持可靠 stdout/stderr 与退出码。
- Studio 转换改为自举同目录 `AWJ.exe` worker 子进程，继续使用 Job Object 管理生命周期；“取消”通过事件请求协作式停止，“强制终止”和运行中关闭窗口只终止编码 worker，不结束 Studio 本体。
- 保留现有 native codec pipeline、visual_quality GPU 指标路径、summary/log 诊断、AVIF 大图模式和实验编码器能力；UI 与 CLI 共用同一套参数解析与批处理服务。
- 更新脚本、帮助文本、README、迁移文档、manifest/resource 和发布清理规则，面向用户的构建目标、命令示例、输出文件与校验文件统一为 `AWJ`。
- 日志文件名从 `log\awj-cli.log` 调整为 `log\awj.log`，与统一发布物命名保持一致。

## 0.6.2 - 2026-06-04

0.6.2 是一次以 visual_quality GPU 指标链路、Studio 任务隔离和交互修复为核心的小版本更新。

- 将 visual_quality Direct3D 11 shader 改为构建期预编译并内嵌 bytecode，Release 运行时不再依赖 `d3dcompiler` 或 `.cso` sidecar。
- 扩展 Visual Quality Search 的 GPU 诊断，summary 与日志可区分 GPU requested/used/path/fallback reason/fallback count。
- 优化 visual_quality 搜索为预测窗口内 lower-bound 二分，lossy q 限定在 1..99，减少 1 次早停和 8/9 次探测之间的跳变。
- Studio 转换改为启动同目录统一 AWJ worker 子进程，使用 Job Object 管理生命周期；“取消”通过事件请求协作式停止，“强制终止”和运行中关闭窗口只终止编码 worker，不结束 Studio 本体。
- 修复 Studio 窗口拖动：除 Slint 标题区域回调外，增加 Win32 `WM_NCHITTEST` fallback，将左侧标题区域识别为 `HTCAPTION`。
- 修复 Studio 先选择输出路径、再选择输入路径时自动覆盖已有输出路径的问题；已有输出路径会保持用户手动指定的内容。
- 清理旧 AVIF/AOM helper 源码和 Studio 同进程 worker 残留代码，转换路径继续收敛为 native codec 与统一 AWJ 发布目标。

## 0.6.1 - 2026-06-03

0.6.1 是一次以 Visual Quality 默认体验、Studio 任务控制和批处理资源规划为核心的小版本更新。

- 重构默认预设策略，Studio 默认从固定编码质量切换为 visual-quality 观感目标，平衡、快速、急速等预设更清楚地区分质量、体积与耗时取舍。
- 完善 Visual Quality Search，补齐 GPU/CPU 切换、未达标候选兜底、候选复用、JXL RGB 输入缓存和更细的编码/解码/指标耗时诊断。
- 强化取消与强制终止路径，CLI、Studio worker、批处理线程和候选搜索增加更细粒度 stop 检查，Studio 运行中支持强制终止并安全回收后台 worker。
- 优化批处理资源规划，根据图像尺寸、输出格式、visual-quality 状态和内存预算区分普通任务、延后任务、内存超限任务与大图模式任务。
- 改进 AVIF 大图提示，按当前构建能力识别 AOM grid 与实验 zenrav1e，队列、日志和 summary 中输出更明确的尺寸、原因与可用处理方式。
- 扩展 summary.csv 与日志诊断字段，记录 visual-quality 分数、GMSD/MS-SSIM、候选次数、GPU/内存回退、速度参数、编码线程、内存预算和阶段耗时。
- 调整 Studio 参数页与设置页说明，补充质量、视觉质量、内存、速度、WIC 兜底、GPU 加速和实验编码器等选项文案，并改用 HarmonyOS Sans SC 字体资源。
- 更新构建版本到 0.6.1，同步 Debug/Release 脚本构建参数，继续保持 native codec 主线和统一 AWJ 发布目标。

## 0.4.0-rc1 - 2026-05-25 (Pre-release)

- 全面转向 Native 编码核心，彻底清理旧版依赖残留，重组为轻量高效的原生 codec 转换架构。
- 重构色彩空间与元数据透传管道，支持 Primaries、Transfer、Matrix、Range、ICC 及 HDR 元数据全链路透传检测。
- 引入 AlphaModePolicy 策略选项，提供针对 Alpha 通道的安全处理机制（保留/丢弃/智能检测）。
- 完善 Studio 级大图转换队列、AVIF grid/zenrav1e 调度入口，防止 AVIF 无损路径静默降级。
- 优化 Studio UI 表现，根据实际构建能力动态置灰未实现后端，限制事件积压，降低常驻内存。
- 强化 helper 进程、写入安全、Raw 校验以及质量搜索路径的安全边界，极大优化取消处理表现，并补齐回归测试。

## 0.3.1 - 2026-05-21

- 重写 Studio 为 WinUI 3 风格左侧导航布局，拆分编码队列、参数设置、大图模式和设置页。
- 编码队列改为默认入口，输入输出和开始/取消/清空等操作集中到队列页。
- 调整导航、下拉框和页面卡片样式，移除多余说明文字与默认下拉黑色焦点边框。
- 大图模式保持轻量占位，不加载图片、不缓存预览资源，页面切换继续使用条件实例化降低常驻内存。
- 记录项目构建约束：日常构建只构建 AWJ，不构建测试可执行文件。

## 0.3 - 2026-05-21

- 移除内置 ImageMagick/MagickWand 后端、构建脚本与运行时复制逻辑，转换路径收敛为 native codec。
- 保留内置 libavif/AOM、实验 zenrav1e、WebP、JXL；Magick 与 ffmpeg 仅作为未来外部集成方向。
- 将 zenrav1e 隔离到内部 AVIF helper，CLI/Studio 主进程不再直接链接 Rust bridge。
- 新增 `--experimental-encoders` 与 UI 实验编码开关，默认 auto 不选择实验编码器。
- 清理 Release 输出，只保留用户可启动的 CLI/Studio，并将 AVIF helper 放入内部目录。

## 0.2.1 - 2026-05-17

- 新增 JXL 输出格式，CLI 支持 `--format jxl`，UI 格式下拉支持 JXL。
- JXL 默认质量为 q95，输出扩展名为 `.jxl`，任务列表和日志显示为 `JXL`。
- JXL 使用当时的 MagickWand 编码、批处理和质量搜索流程。
- JXL `--speed 0..10` 映射为 ImageMagick `jxl:effort`；用户可通过 `--define jxl:effort=...` 或其他 `jxl:*` define 覆盖。
- JXL 下禁用手动 chroma sampling；位深留空保持原图语义，显式设置时透过 `MagickSetImageDepth`。
- 启动编码前检测 ImageMagick runtime 是否支持 JXL，不支持时提示重新构建带 JPEG XL delegate 的 runtime。
- 更新 ImageMagick 构建脚本、CLI smoke 脚本和文档，说明最小 runtime 构建包含 JXL coder。
- 修复静态 Release CLI 在部分环境首次输出前访问冲突的问题。

## 0.2 - 2026-05-16

- 增强 Release 构建复现性，默认使用自编译 ImageMagick runtime 与静态依赖组合。
- 改进 Studio UI 渲染稳定性、字体与 DPI 表现。
- 改进转换诊断、日志、summary 和错误提示。
- 增强输入路径选择、拖放处理和批处理稳定性。

## 0.1 - 2026-05-16

- 初始 C++23 / Slint / MagickWand 迁移版本。
- 提供 AVIF/WebP CLI 批处理和 Studio 桌面 UI。
