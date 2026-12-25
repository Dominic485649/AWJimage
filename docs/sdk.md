# AWJimage C ABI SDK

AWJ 的 SDK 可以直接接收内存里的帧，把编码结果交回调用方。单张图片用 `awj_encode`，已有完整图片文件的字节可用 `awj_transcode_image`。需要连续传帧时，参见下文的 `awj-stream`。桌面应用的单帧 scRGB 管道另有[命令行示例](cli.md#单帧-scrgb-管道)。

自 1.5.3 之后的版本起，SDK 仅承诺兼容 C++20 调用方。使用 `awj/awj.h` 和 `AWJimage::SDK` 接入，动态库保持 C ABI v1。此要求适用于调用方，SDK 库本身仍使用 C++23 构建。

1.5.0 新增 `AWJ_CODEC_JPG`，数值仍为 4。旧名 `AWJ_CODEC_JPEGLI` 保留为别名，`AWJ_ABI_VERSION` 仍为 1。请使用与目标系统、架构、结构布局和调用约定相符的 SDK。

SDK 和桌面程序分包提供。许可证见 `LICENSE`，第三方许可见 `THIRD_PARTY_NOTICES.txt` 和 `licenses/`。

## 1.5.2 的完整转换接口

Windows x64、Linux x64 和鸿蒙 ARM64 API 26 共用 `awj/awj.h`。本次为本地 SDK 构建，沿用 ABI 1。原有结构体与释放方式不变。旧程序可继续调用 `awj_encode` 和 `awj_transcode_image`。需要在同一程序中兼容旧动态库时，先查询能力，再动态解析新增符号。直接链接新增符号的程序需要 1.5.2 或更高版本的动态库。

| 能力位 | 入口和用途 |
| --- | --- |
| `AWJ_CAP_CONVERSION_OPTIONS` | `awj_conversion_options_init` 初始化，`awj_validate_conversion` 校验内存转换参数，`awj_encode_ex` 编码现有帧，`awj_transcode_image_ex` 处理完整图片字节 |
| `AWJ_CAP_JPEG_INPUT` | 两个图片字节入口都接受 `AWJ_INPUT_JPEG`，可处理普通 JPG 和 ISO 21496-1 增益图 JPG。原有 `AWJ_INPUT_JPEG_GAIN_MAP` 仍要求有效增益图 |
| `AWJ_CAP_FILE_PIPELINE` | `awj_run_cli` 处理文件、目录、预设、查询以及 scRGB 管道。该入口能修改文件系统，只能使用可信参数 |

### 内存帧和原图字节

`argv` 是独立 UTF-8 字符串数组，不包含程序名。一个值占一个元素，含空格的路径也只占一个元素。所有指针都需保持到同步调用结束。用 `awj_conversion_options_init` 设置结构大小与 ABI 版本，其余字段初始为零。示例中的调用方持有 context、原始 JPEG 字节和结果指针。

```c
#include <awj/awj.h>

awj_status convert_cover(awj_context* ctx, const uint8_t* jpeg, uint64_t size,
                         awj_result** result) {
  const char* args[] = {"-f", "jxl", "-d", "8", "--jpeg-lossless", "--keep-metadata"};
  awj_conversion_options opt;
  awj_conversion_options_init(&opt);
  opt.argc = (uint32_t)(sizeof(args) / sizeof(args[0]));
  opt.argv = args;
  opt.max_output_bytes = 64ull * 1024 * 1024;
  opt.flags = AWJ_CONVERT_STILL_ONLY;
  return awj_transcode_image_ex(ctx, AWJ_INPUT_JPEG, jpeg, size, 1, &opt, result);
}
```

- 原图可传 `AWJ_INPUT_HEIF`、`AWJ_INPUT_AVIF` 或上述两种 JPEG。HEIC 使用容器主图，识别方向、ICC 和受支持的 HDR 增益图。无标记的 HEIF、AVIF 仅在 `assume_untagged_srgb=1` 且满足条件时采用 sRGB。调用方应把原始图片资源交给 SDK，分离存储的动态照片只传照片部分。
- `AWJ_CONVERT_STILL_ONLY` 让 AVIF 使用静态主图或首帧。普通 JPEG 在首张图的 EOI 结束处截断，避免把附加视频写入 JXL 的重建数据。ISO 增益图 JPEG 保留配对图层的解码路径。SDK 不解析独立的视频文件。
- `awj_encode_ex(ctx, frame, &opt, &result)` 复用 `awj_frame_create` 创建的帧。已解码像素无法恢复原始 JPEG 码流。设置 `copy_policy=AWJ_COPY_REQUIRE_BORROWED` 时遵循原有帧导入约束，压缩字节输入返回 `AWJ_COPY_REQUIRED`。
- 用 `awj_result_data`、`awj_result_size` 读取结果，再调用 `awj_result_release`。结果有效期内用 `awj_result_flags` 查询标志。`AWJ_RESULT_JPEG_RECONSTRUCTION` 表示 JXL 具备可逆 JPEG 重建数据，缩放、去除元数据、增益图或不兼容码流等会走像素路径。`AWJ_RESULT_VISUAL_QUALITY_MISSED` 表示返回了未达到目标的候选。
- `max_output_bytes` 限制交还给调用方的字节数，0 使用 context 内存预算。该限制不约束文件大小，也不表示编码器在生成结果之前就能预知大小。内存入口拒绝路径、文件操作、预设文件、CPU 亲和性和管道控制参数。

### 格式默认值及联动

新入口调用 CLI 解析器，省略参数会使用目标格式的默认值。旧 `awj_encode_options_init` 继续使用原来的质量 80、速度 6。可先用 `awj_validate_conversion` 校验参数，输入类型、尺寸和 HDR 信号等条件在实际转换时检查。

| 格式 | 默认质量 | 默认速度 | 位深 | 颜色表示和采样 |
| --- | ---: | ---: | --- | --- |
| AVIF | 70 | 5 | 8、10、12 | 默认 YUV，也可选 RGB。YUV 支持 auto、444、422、420、400，RGB 固定 444 |
| WebP | 95 | 4 | 8 | 自动 |
| JXL | 85 | 6 | 8、10、12、14、16 | 默认 XYB，可选 RGB。可逆 JPG 转封装要求 8 位、保留元数据 |
| JPG | 90 | 不传 | 8 | 默认 YUV，可选 XYB。采样 auto、444、422、420。参数使用 jpg，SDK 兼容 jpgli |
| PNG | 100 | 不传 | 8、16 | 自动，禁用视觉质量 |

- `--quality` 与可选的 `--visual-quality` 各自保留。均为正整数，超过 100 按 100 处理，指定视觉质量时优先搜索。默认允许回退，`--no-visual-quality-fallback` 要求达到目标。支持速度的格式接受 0 到 10。
- `--resize` 支持 auto、none、manual、upscale、downscale、fixed。可组合 `--width`、`--height`、`--long-edge`、`--short-edge`、`--scale`。fixed 可使用目标画布，或单独指定百分比。
- `--color` 可选 source 跟随源。`--alpha` 支持 auto、force、off。`--gainmap` 支持 off、auto-1/16（默认）、auto-1/4、auto-full、force-1/16、force-1/4、force-full。强制生成要求 HDR 输入。原色、传递函数、矩阵和范围沿用 CLI 的 CICP 参数。
- JPG 的 `--jpg-progressive` 默认 2，可选 0、1、2。禁用哈夫曼优化时同时传 `--jpg-progressive 0 --no-huffman`。AVIF 支持自动渐进或 2 到 4 层的尺寸、比例、质量与透明通道质量设置，动画支持调优与关键帧间隔。

### AVIF 的 AOM 参数

`awj_validate_conversion`、`awj_encode_ex`、`awj_transcode_image_ex` 和 `awj_run_cli` 通过已有的 `awj_conversion_options.argv` 接收参数。选项名和值各占一个 UTF-8 字符串，不加 shell 引号。

```c
const char *args[] = {"-f", "avif", "--aom-params", "sb-size=64:deltaq-strength=150"};
awj_conversion_options options;
awj_conversion_options_init(&options);
options.argc = sizeof(args) / sizeof(args[0]);
options.argv = args;
```

静态和动画共用透传设置，覆盖颜色、Alpha 和增益图。仅有损静态默认传入 `deltaq-strength=125`。当前版本会跳过 `delta-lf-mode=1` 并发出警告，以避免大图编码崩溃。RGB 转 4:2:0 默认使用 SharpYUV。显式 AWJ 设置优先，冲突警告由 `message` 回调接收。内存接口拒绝外部文件及多遍日志参数。参见 [AOM 参数和预设优先级](cli.md#avif-的-aom-参数)。

### 文件、预设、查询和 scRGB

`awj_run_cli(ctx, &opt, input, size, &result)` 直接调用原生处理流程。常规文件及查询传入 `NULL, 0`，并把 `flags` 和 `copy_policy` 留为零。无需安装 AWJ 程序。该函数不更改标准输入输出或注册信号处理器。

- 用 `--lang zh --help-all` 获得当前平台的完整参数表。`--help`、`--version`、`--list-presets` 各自单独调用。结果使用 UTF-8，按字节长度读取，不保证有结尾零。
- 文件任务请明确指定 `-i`。例如 `-i input -o out -f avif --preset-file photo.jsonc --template {name}_{index} --collision number --log`。支持目录、同名策略、元数据、日志、命名和平台选项。按名称查询预设使用宿主程序旁的 preset 目录，读取时不迁移原文件。允许从 JSONC 加载低优先级参数、格式字段和高优先级参数。移入回收站必须由调用方显式传入 `--delete-source`，并取决于系统回收站服务。
- `-o -` 返回单张编码字节，`--stdout-scrgb` 返回线性 BT.709、RGBA FP16 小端紧密排列的裸帧。`--stdin-scrgb WxH` 要求 `input` 恰好有宽 × 高 × 8 字节。可用 `--in-range`、`--out-range` 指定 auto、sdr 或 hdr。裸帧参考白为 80 nit，自动检测缺少依据时回退到 SDR。
- 文件写出成功时返回空结果，仍需释放。`message(user, text)` 可接收进度和警告，文本在回调结束时失效。回调可能来自工作线程，不能抛异常或销毁当前对象。文件批处理失败时，已完成的文件会保留。
- `--threads` 和 `--memory` 受 context 上限约束，默认 context 为 1 线程、512 MiB 单帧、1 GiB 内存。解除 CLI 限制仍受调用方预算限制。显式 `--cpu-affinity` 在 Windows 临时设置进程掩码，可能影响同进程的其他工作，在 POSIX 系统设置调用线程掩码，结束时尝试恢复。宿主无法接受此影响时请省略。
- `--timeout` 为 1 到 1440 分钟，默认 20。单次内存或管道转换、批处理中的单项到期后会请求停止本次调用，返回 `AWJ_TIMEOUT`，可继续使用 context。取消需要编码器配合。`awj_context_cancel` 永久取消整个 context。
- 失败时结果指针清空，立即读取当前线程的 `awj_last_error()`。无效参数返回 `AWJ_INVALID_ARGUMENT`，能力或输入不支持返回 `AWJ_UNSUPPORTED`，超限返回 `AWJ_LIMIT_EXCEEDED`，预算正被占用返回 `AWJ_BUSY`，文件批处理失败返回 `AWJ_IO_ERROR`，取消返回 `AWJ_CANCELLED`。

## 选择平台

| 平台 | 支持范围 |
| --- | --- |
| Windows x64 | MSVC 构建。CPU 帧、共享内存、D3D11 纹理和可选的 FFmpeg 帧桥接 |
| Linux x86_64 | Clang 23 构建。CPU 帧、匿名共享内存、帧流和可选的 FFmpeg 帧桥接 |
| HMOS ARM64 / API 26 | 交叉编译的 CPU 编码库。验证范围包括目标程序链接、导出和归档，尚未验证真机加载和运行 |

WARP 测试可以检查 D3D11 回读、映射和资源池行为。实际显卡上的 HDR 采集、跨设备纹理共享及 FFmpeg 硬件解码需要在目标环境另做验证。

## 复制与无文件保证

| 入口 | 实际边界 |
| --- | --- |
| `awj_frame_create` | 按值复制描述符，不复制像素；来源内存与 ICC 保持到最后一个 frame release |
| FFmpeg 引用计数软件帧 | 使用来源库的 `av_buffer_ref/unref` 保持像素地址，不克隆 AVFrame、字典或未知 side data；ICC 可复制 |
| FFmpeg 非引用计数帧 | strict 拒绝；兼容模式按有效裁切范围逐行复制，并报告 `input_copy_bytes` |
| 共享内存 | 生产者直接写槽位，消费者借用映射；已有私有帧搬入槽位仍然是生产者侧复制 |
| 已可读 staging 纹理 | Map 后可直接借用，来源不能改写/复用；NV12/P010 等后续规范化仍可能需要转换 |
| 普通 GPU/WGC 纹理 | 软件编码器需 Copy/readback；返回帧借用有界 staging 的 RowPitch，不再额外紧凑化，除非目标编码器需要 |
| stdin/普通 OS 管道 | 复用接收缓冲，不创建输入临时文件；OS/接收复制不能消除，不称为零复制 |

`AWJ_COPY_REQUIRE_BORROWED` 拒绝已发生搬运的帧，以及目标入口必须执行的负 stride 重排、BGRA 交换、半平面拆分、JXL 紧凑化和非居中色度相位规范化。编码本身所需的色彩/位深转换和第三方编码器工作存储不能据此称为端到端零复制。

诊断分别提供 `input_copy_bytes`、`conversion_bytes`、`gpu_copy_bytes`、`gpu_readback_bytes`。`encoder_internal_copies_known=0` 表示编码器内部复制未知；`conversion_bytes_known=0` 时，转换量只是已观测下界，0 不代表没有转换。共享槽位前的生产者复制不在消费者的可观测范围。

默认内存 API 不扫描来源文件、不创建 raw/PNG 输入快照、候选文件、日志或报告，编码结果由 `awj_result` 持有。显式文件 sink 才写最终输出；应用的最终文件事务暂存与输入中间文件是不同边界。不能保证 OS 换页、驱动缓存和转储绝不写物理磁盘。

## 构建与安装

在 Windows 上用 `scripts/build-sdk.ps1` 可以单独构建 SDK。缓存、安装目录和编译文件都在当前工作目录的 `build/` 下。

```bash
pwsh -NoProfile -File scripts/build-sdk.ps1 -BuildDirectory build/sdk-native-msvc
```

脚本通过 Visual Studio 定位工具初始化当前进程的 x64 MSVC 环境；可用 `CompilerDirectory` 显式指定可信 MSVC 工具目录，不接受 clang-cl 替代。应用与 SDK 保留 Release `/O2 /Ob2 /Oi /Ot /Gy /Gw /GF` 和 `/GL`、`/LTCG`、链接裁剪；应用最低 AVX2，独立 SDK 保留 x64 基线与编解码器运行时 SIMD 分派。生成器目标 profile、编译器/链接器摘要与本轮原始命令共同保留。`-CoreOnly` 只构建帧、队列、协议和所选平台适配器，`awj_encode` 返回 UNSUPPORTED，不能将其称为完整编码 SDK。

可选配置：

- `AWJ_SDK_NATIVE_CODECS=ON`：项目锁定的五种编码器。
- `AWJ_SDK_D3D11`：仅 Windows；`AWJ_SDK_SHM`：Windows/Linux，分别选择原生实现，不表示 Linux GPU 或 HarmonyOS 已验证。
- `AWJ_SDK_FFMPEG=ON`、`AWJ_SDK_AVUTIL_INCLUDE_DIR`：编译可选 AVFrame 桥接，**不查找或链接 avutil 导入库**。
- `AWJ_SDK_TOOLS=ON`：构建 `awj-stream`。
- `AWJ_SDK_FFMPEG_TEST_AVUTIL`：仅测试来源动态库的绝对路径，不安装/分发此 DLL 或 `.so`。

视觉质量分析固定使用 CPU，不需要 FXC/DXC/Vulkan shader 构建依赖；D3D11 帧导入独立于指标计算。

Linux 版采用 Clang 23 和 libc++。发布包私有静态链接 C++ 运行库，仅导出公共 C 接口。调用方可以自行选择支持 C++20 的编译器和标准库。部署前请核对目标系统的 ELF 依赖和内核能力，尤其是下文的共享内存要求。

只安装本 SDK 的组件，避免同时安装第三方依赖的内部包：

```bash
cmake --install build/sdk-native-msvc --prefix build/sdk-install --component AWJimageSDK
```

安装后的 `AWJimage::SDK` 公开 C 头和动态库或导入库，并向 CMake 调用方声明 `cxx_std_20`。库内部的 C++23、私有模块和第三方静态库依赖均留在 SDK 构建端。当前验证/交付为动态库；没有验证或交付独立静态 SDK，不能把 DLL 的 `.lib` 导入库误称为静态库。

独立 C++20 示例位于 `examples/basic/`，实际调用全部五种内存编码器。

```bash
cmake -S examples/basic -B build/sdk-consumers -DCMAKE_PREFIX_PATH=<SDK安装目录>
```

```bash
cmake --build build/sdk-consumers --config Release
```

```bash
ctest --test-dir build/sdk-consumers -C Release --output-on-failure
```

CMake `find_package(AWJimage 1.3 CONFIG REQUIRED)`，可要求 `D3D11`、`SHM`、`FFMPEG`、`NATIVE_CODECS` 组件。FFmpeg/HarmonyOS 额外约束不会污染通用帧 ABI。

### HMOS 原生交叉构建

`scripts/build-hmos-sdk.sh` 是 WSL/Linux 原生入口，构建锁定的目标依赖、完整五编码器 SDK 与七个目标测试程序，并安装到全新的项目结果目录。通过 `--native-sdk` 指定已校验的 Native26 目标输入，`--vcpkg-root` 指定原生 vcpkg，`--work-root` 指定当前仓库或包含 `src` 的 AWJ 专属根。`--cmake` 可选择 CMake 3.30+，`--jobs` 默认 1。此入口不执行 ARM64 目标程序。

```bash
bash scripts/build-hmos-sdk.sh --work-root "$HOME/AWJimage" --native-sdk "$AWJ_OHOS_NATIVE_ROOT" --vcpkg-root "$VCPKG_ROOT"
```

若 Native SDK 安装在 Windows，先仅复制本 profile 使用的 metadata、sysroot/usr/include、sysroot/usr/lib/aarch64-linux-ohos、llvm/include/libcxx-ohos/include/c++/v1、llvm/lib/aarch64-linux-ohos 下的 libc++_static.a 与 libunwind.a，以及 llvm/lib/clang/15.0.4/lib/aarch64-linux-ohos 下的 builtins 与两个 CRT 对象；复制前后逐文件核对 SHA-256。不要从 Windows 挂载目录编译，也不随 SDK 分发整套华为 Native SDK。

`cmake/prepare-ohos-clang23-resource.cmake` 校验 26.0.0.105/API26 与 15004/ABI1/__n1，在项目私有目录组合 Clang23 自带头和原始 Native CRT/builtins；只适配驱动要求的 CRT 文件名，不修改原始安装或升级运行库。通用 `llvm/include/c++/v1` 的 __1 头不能替代目标 libcxx-ohos 头。

OHOS 私有兼容层使用固定 tl::expected 与 fmt，补齐实际使用的 expected、宽字符 UTC 格式化、有限 ranges 算法、共享轮询取消状态及 join 型 worker。桌面保留标准实现；错误赋值先拥有目标 string 类型，worker 的内存失败记录不二次分配，全部 join 后才翻译错误。私有依赖不安装为公共 C++ 接口，许可及固定源码摘要随源码保留。

HMOS 安装仅提供 awj.h、真正的 libawj_sdk.so、CMake package、示例和许可；保持 C ABI v1，CPU 编码覆盖 PNG/JPG/WebP/AVIF/JXL。D3D11、桌面 SHM、GPU 指标、FFmpeg 桥接及流 CLI 在本 profile 关闭。ArkTS Node-API、PixelMap/NativeBuffer 和 HAP 收集加载另行验证，不能由 `.so` 链接成功推断。

HMOS 包内的 `VALIDATION.txt` 说明交叉构建的验证范围。链接测试覆盖目标程序和安装包消费者。真机加载、编码及应用打包需要在目标平台另行验证。

## 公共 C ABI 与生命周期

公共头：`awj.h`、可选 `awj_d3d11.h`、`awj_shm.h`、`awj_ffmpeg.h`。Windows 是默认对齐的 x64 C ABI、`__cdecl`；不要以不同 packing 编译结构。结构包含固定宽度整数、指针/长度、size/version 和 reserved；ABI 1 当前要求准确结构大小，reserved 为 0，不接受随意的前缀截断。原生结构不作为网络/wire 布局。

- 使用 `*_init`，再覆盖字段。frame layout/diagnostics 等输出结构先设置 size/version。
- 状态码不跨边界传异常；`awj_last_error()` 是当前线程 UTF-8 缓冲，保存到本线程下一次可能失败的调用之前。
- 所有分配在分配模块释放。调用方不得 `free/delete` result/frame/context，也不得先卸载 SDK 再释放对象。
- `awj_frame_create` 只复制描述符，owner retain/release 必须同时提供或同时省略；成功 retain 一次，最后一次 release 恰好归还一次。owner 必须涵盖像素和 ICC 的真实来源。
- owner 为空时，调用方保证全部来源存储在 frame 最后释放前有效且不变。适配器与传输返回的 SDK storage 会自行保活。
- `release` 可在最后一个引用释放的线程执行，不持内部队列/pool 锁。回调不得抛异常，不得销毁当前正在调用的 context/channel/reader，或重入销毁仍在使用的同一对象。
- `awj_encode` 同步完成，但 context 可有多个受预算准入的调用；调用方保持帧不可变，不并发销毁句柄。
- `awj_context_cancel` 永久取消此 context。destroy 前需等待所有使用该 context 的 API 完成；已导入/借出的 frame 可以晚于 context 释放。
- result 数据指针有效到 result release；来源 frame 可以先释放。
- 队列有固定容量，只接受带真实所有权回调或 SDK storage 的帧。push 成功才增加引用；pop 移交该引用，close 可 drain，destroy 前必须 join 全部队列调用。队列取消通过 close，不与 context 自动联动。
- context 的帧上限、传输槽位、pool 和编码准入均有界；预算是 SDK 上限/工作集准入，不是对第三方分配或进程总 RSS 的硬沙箱。

## CPU 帧与色彩

`awj_plane.data` 为分配区起点，`size` 是真实可读范围，`offset` 为首行位置，`stride` 为有符号行距。支持 padding、负 stride、不同平面地址；只访问有效行字节，不要求最后一行之后的 padding 存在。SDK 能检查描述范围和整数溢出，不能探测任意地址是否真实可读。

支持 RGBA8/BGRA8/RGB8/gray8、RGBA16/gray16、RGBA FP16、8/10/12/16-bit planar YUV420/422/444、NV12、P010。多字节 CPU 样本为小端；P010 的有效 10 位在 word 高位，普通 10-bit planar 样本在低位。使用 `awj_frame_layout` 获取奇数尺寸的准确平面行宽/行数，不自行用 floor 除二。

- 色彩使用 CICP primaries/transfer/matrix、range（0 limited、1 full、-1 未指定）、chroma location、alpha、ICC 与线性参考白。
- 编码必须明确源 CICP/range 或提供 ICC；YUV 仍必须提供 matrix/range，ICC 不能替代 YUV 采样矩阵。
- FP16 编码必须明确 transfer=8（linear）和正参考白亮度。WGC/scRGB 为 BT.709、linear、RGB、full、80 nits；不能对所有 FP16 猜测这一语义。
- 非居中 subsampled chroma 按 AVChromaLocation 1..6 显式重采样到规范化 RGB，再编码；strict 模式拒绝该转换。未指定的色度相位沿用原文件管线的居中约定，不声称从裸流恢复了丢失信息。
- FFmpeg crop_left/top 的奇数子采样相位裁切当前明确拒绝，不静默取整。硬件帧的左/上裁切也暂不支持。
- 缺失元数据、未知格式/硬件后端、越界、预算不足均明确返回状态，不隐式落盘或下载到未知路径。
- `lossless=1` 是编码器模式，不保证色彩/采样转换无损；JPEGli 不提供像素无损，明确拒绝，不以 q100 冒充无损。

C++20 用例见 `examples/basic/basic.cpp`，包含创建 context、借用像素、内存 PNG 编码和按分配方释放。用 `awj_frame_row` 可以核对导入地址身份；不能以执行耗时推断零复制。

## 自动 SDR/HDR 编码

`awj_encode` 与文件转换共用呈现策略。外部软件传入的单帧 HDR 仍视为单层。

带有 `AWJ_CAP_ENCODED_IMAGES` 的构建可用 `awj_transcode_image` 直接提交含 ISO 21496-1 增益图的 JPEG、静态 HEIF 或 AVIF 字节。调用在内存中同步解码和编码。调用方需保留输入至返回，使用 `awj_result_release` 释放结果。双层输出使用与桌面文件转换相同的呈现策略。读取无 ICC、无色彩标记的 HEIF 或静态 AVIF 时，可将 `assume_untagged_srgb` 设为 `1` 明确采用 sRGB。混合 AVIF 按原始码流位置区分独立主图与借用序列采样的封面。独立主图走静态输出。纯序列输出 AVIF 或 WebP 时保留动画，输出 PNG、JPG 或 JXL 时处理首帧。

| 单帧输入 | PNG / JXL / AVIF | JPG | WebP |
| --- | --- | --- | --- |
| SDR | SDR 单层，不增加 Gain Map | 普通 SDR JPEG | SDR 单层 |
| 有明确颜色解释的 HDR | HDR 单层，不增加 Gain Map | 自动高光滚降生成 SDR 底图，再用 ISO Gain Map 保留 HDR | 自动高光滚降为 SDR 单层 |

高光滚降复用 libplacebo spline tone mapping 与 perceptual gamut mapping，不以截断高光或改标签替代像素处理。JPEG 的 SDR 底图不单独宣称保留完整 HDR；HDR 由增益图重建。颜色／位深转换仍可能分配工作存储，不改变复制诊断与 owner 生命周期合同。格式只支持 SDR 不构成自动转换的失败理由；无效颜色、损坏输入、明确不支持的 lossless/visual-quality 组合、预算和取消仍按既有状态码报告。

当输入文件同时有 SDR 和 HDR 两种呈现时，默认的 JPG 使用 SDR 底图，AVIF 和 JXL 使用 HDR 主图。桌面应用还可以选择增益图的大小、强制生成或关闭。详见[增益图说明](hdr.md)。

## WGC / D3D11

调用方在持有有效 WGC capture frame 时提交其 texture、ContentSize 及 owner。**单纯 AddRef 底层 texture 不保证捕获内容不会被 frame pool 重用。** resize/recreate/device lost 后，不得把旧代资源继续当新内容使用。

`awj_d3d11_import` 接受同进程纹理，或 `device + shared_nt_handle`。共享资源必须由来源合法创建并通过控制通道传递/复制 NT 句柄；普通 WGC texture 不会自动变为跨进程共享纹理。裸整数在另一个进程中不是有效 HANDLE。

来源明确完成同步时设置 `AWJ_D3D11_SOURCE_READY`；否则使用 keyed mutex 与 acquire/release key。timeout 约束 keyed mutex 获取，不保证强制打断驱动 Map/Copy。提交 copy 后，即使取消也必须等来源不再被 GPU 使用，才能归还 WGC capture frame。

context 必须开启 D3D 多线程保护，或调用方用 `AWJ_D3D11_CALLER_SERIALIZED` 保证所有外部/SDK D3D 调用（包括最后一个 frame release 中的 Unmap）串行化。SDK 不改变外部设备全局线程保护设置，拒绝 SINGLETHREADED device。

普通 GPU texture 使用最多 3 个可复用 staging 槽位，返回帧持有 Map，释放后才复用。有效区域只采用左上角 width/height，半平面按 2x2 单元复制必要样本，不将未定义边缘当有效像素。直接可读 staging 在借用期间保持来源 owner；普通 copy/readback 在 Map 完成后即可归还来源。

## FFmpeg 桥接

编译时必须使用与来源动态库（Windows DLL／Linux `.so`）**精确版本匹配**的 libavutil 公共头。当前验证使用固定提交 `d8990137eec96e8ead292f5de2fc2c6de450e676`，libavutil 61.18.100。可查询 `awj_ffmpeg_expected_avutil_version()`；不同版本的 `AVFrame` 不能跨此适配器使用。

`awj_ffmpeg_api` 由调用方提供 `avutil_version`、`av_buffer_ref`、`av_buffer_unref` 三个 C 函数指针和可选 module_owner。必须来自同一匹配的 libavutil。SDK 不加载、不硬链接、不分发 FFmpeg；调用方从可信绝对路径加载并保持运行库直到最后一次 buffer_unref 返回。

只引用像素 buffers 与必要的 hw_frames_ctx，不读取/转移 `private_ref`，不克隆未知字典或 side data。支持常见 CPU 像素、linesize、crop、CICP/range、alpha、ICC、pts/time_base；有有效 pts 却无 time_base 时必须显式补入。导入成功后可释放原 AVFrame，但在 SDK 引用存在时不能绕过 FFmpeg 可写性契约继续写同一像素存储。

D3D11 硬件帧走平台适配器，保持 AVBufferRef 到资源使用结束；其他未实现的硬件格式返回 UNSUPPORTED，不把 opaque `data` 当 CPU 指针或静默调用硬件下载。

SDK 包不附带 FFmpeg 运行库。常规 FFmpeg 命令可以通过管道向 `awj-stream` 传递原始帧。使用共享内存槽位需要调用方接入下面的接口。

## 共享内存

`awj_shm_create/open` 是当前用户范围的 Windows/Linux 本机 SPSC 通道；名称限制 1..64 个 ASCII 字母/数字/`-`/`_`，建议通过可信控制通道传递不可预测随机名称。Windows 对象 ACL 限制当前用户与 SYSTEM；Linux 用 `SO_PEERCRED` 限制相同 effective UID。均不开放网络服务，也不提供针对恶意同权限进程的完整防篡改隔离。

生产者 `begin_write` -> 直接写槽位紧凑平面与尾部 ICC -> `commit`；消费者 `receive` -> 持有 frame -> `frame_release`。WRITING/READY/READING 都占槽位；不得在 commit 后继续写或在消费完成前复用。满队列返回 BUSY/超时，拒绝无界扩容。token/代次防止迟到提交/归还误用。

通道使用显式 little-endian 元数据，不把 `std::atomic` 或 C++ 对象布局当公共跨进程 ABI。Windows 使用 Win32 mutex/events、进程句柄和创建时间；Linux 使用预留 backing 的匿名 `memfd`、大小 seals、`SCM_RIGHTS`、process-shared robust pthread mutex、共享 futex 与内核提供的 `pidfd`，不创建命名 shm／业务文件节点，也不把复用的 PID 当原进程。Linux 两端须处于相同本机 IPC／网络命名空间，使用兼容的 pthread 布局；需要 `SO_PEERPIDFD`、`memfd` seals 和 `pthread_mutex_clocklock` 支持，不具备时明确失败，不退回磁盘文件。通道绑定 create/open 的进程，不得在 fork 后使用继承句柄，应 exec 后重建。

生产者或消费者异常退出会使通道进入不可恢复 I/O 错误，不偷回仍借出的槽位。已经借出的 frame 保持映射有效，channel/context 可先释放。Linux 仅用 socket 传小型控制消息与 fd，不传像素；消费者预算等验证通过并 ACK 后才占用唯一连接，失败连接不永久抢占消费者身份。FIFO 按 begin 的 token 排序，未提交的早期槽位会阻塞后续 READY，直到提交、abort 或 close。

正常 close 唤醒并允许 drain 已提交帧；EOF 表示关闭且无待取帧。mutex abandoned／owner-dead、损坏头或状态无效均失败。归还槽位的锁等待有界，失败后当前映射标记不可继续使用，不能把这种失败当已成功归还。共享内存 API 的 timeout 为 0..60000 毫秒；0 不阻塞，返回 BUSY，正超时返回 TIMEOUT。同名对象在最后一个拥有者销毁后才可重建；Linux 不留下 abstract socket／命名 shm 文件清理负担。

## 二进制帧协议与流工具

`awj-stream` 仅包含公共 C 头，通过 C ABI 调用 SDK，不依赖项目私有 modules。默认输入 `AWJFRM1`，输出 `AWJRES1`；`--raw` 接收紧凑 rawvideo，必须显式提供格式、尺寸与 `--color`。stdin/stdout 是二进制，所有说明/日志写 stderr；没有文件输出参数，需要时由调用方显式重定向最终输出。

输入等待为每帧 60 秒，短读与任意碎片正常处理；截断失败后不继续解释剩余字节。CLI 的 stdout 写入采用平台同步 I/O，不能承诺对不配合消费者的写阻塞强制超时；应用内调用可提供符合期限契约的 I/O 回调。Ctrl+C 会请求 context 取消，不能强制中断第三方驱动/编码器的不合作阻塞。

`--single` 只接受单帧输入，输出原始编码码流，不能用于无分帧拼接多张图。默认多帧模式允许帧描述变化，通过结果长度界定码流，不把任意编码格式无边界拼接。

示例（以下命令需要在支持二进制 native 管道的 shell 中执行；不能让旧文本管道改写字节）：

```bash
ffmpeg -f lavfi -i testsrc=size=640x360:rate=1 -frames:v 2 -pix_fmt rgba -f rawvideo pipe:1 | awj-stream --raw rgba8 640 360 --color 1 13 0 1 --codec png --lossless > frames.awjres
```

单帧可用 `AWJ --stdin-scrgb 2560x1600 --in-range hdr -f avif -o -`。反向使用 `AWJ -i input.jxr --stdout-scrgb`。连续帧由 `awj-stream` 处理，裸流示例为 `--raw rgba16f W H --color 1 8 0 1 --reference-white 80 --alpha straight --single`。

### AWJFRM1 输入

固定 160 字节头，所有整数 little-endian，float 为 IEEE-754 位模式，时间戳为 int64 位模式；不是直接发送 C 结构。

| offset | 字段 |
| --- | --- |
| 0 | `AWJFRM1\0`，8 字节 |
| 8 / 12 | version=1 / header_size=160，u32 |
| 16 / 20 / 24 / 28 | width / height / format / bit_depth，u32 |
| 32 / 36 | plane_count / alpha，u32 |
| 40 / 48 | frame_id u64 / timestamp i64 |
| 56 / 60 | time_base_num / time_base_den，u32 |
| 64..80 | primaries / transfer / matrix / range / chroma_location，5 个 i32 |
| 84 | linear_reference_white_nits，float |
| 88 / 96 | icc_size / payload_size，u64 |
| 104..135 | row_bytes[4]，u64 |
| 136..151 | rows[4]，u32 |
| 152 | reserved=0，u64 |

payload 是各平面逐行的有效像素字节，再附 ICC，不传 padding。尺寸/格式派生的平面布局必须与头一致，接收器校验长度、溢出和预算。reader 保留固定槽位，全部借出时返回 BUSY；frame 可比 reader/context 活得更久。

### AWJRES1 输出

固定 40 字节头：0=`AWJRES1\0`，8=version u32(1)，12=header_size u32(40)，16=frame_id u64，24=codec u32，28=reserved u32(0)，32=encoded_size u64；随后紧跟对应长度的完整编码结果。失败走非零退出码/stderr，不输出伪造成功结果。

## 安装后的检查

先用安装目录中的公共头文件和库编译示例。Windows 用 `scripts/verify-sdk-exports.ps1` 检查 DLL 导出，Linux 使用 `scripts/verify-sdk-exports.cmake`。桌面版还可运行 `awj-stream` 的单帧和多帧示例，核对输入长度、截断处理和输出格式。

按平台选择 `AWJ_SDK_Win_x64.zip`、`AWJ_SDK_Linux_x64.tar.gz` 或 `AWJ_SDK_HMOS_arm64_api26.tar.gz`。用同版本的 `SHA256SUMS` 核对下载内容。对应源码和 SDK 的打包流程见[发布指南](release.md)。
