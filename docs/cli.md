# AWJ 命令行

[返回首页](../README.md) · [日常用法](guide.md) · [HDR 和增益图](hdr.md) · [English](cli.en.md)

在解压目录打开 PowerShell，运行 `.\AWJ.com -h`。Linux 把下面的 `.\AWJ.com` 换成 `./AWJ`，路径分隔符换成 `/`。不带参数启动图形界面时，Windows 用 `AWJ.exe`。

```powershell
.\AWJ.com -h
.\AWJ.com --help-all --lang zh
.\AWJ.com --version
```

`-h` 列出常用参数，`--help-all` 还列出高级选项、参数限制、命名变量和例子。默认 `--lang auto` 跟随系统，也可指定 `zh` 或 `en`。交互终端支持彩色输出，设置 `NO_COLOR` 可以关闭。重定向的帮助文本、日志和新建 CSV 均使用无 BOM 的 UTF-8。

## 拿来就能改的例子

```powershell
# 整个目录转 AVIF。输出目录最好放在输入目录之外
.\AWJ.com -i .\photos -o .\avif

# 生成两边各减半的 WebP，文件名加上 small
.\AWJ.com -i .\photos -o .\web -f webp -q 90 --resize fixed --scale 50 -m "{name}_small"

# 把一张 HDR 截图发给朋友
.\AWJ.com -i .\scene.jxr -o .\share -f jpg --color yuv --gainmap auto-1/16 --strip

# 把 16 位 PNG 转成 JXL，保留目标像素的精度
.\AWJ.com -i .\scan.png -o .\archive -f jxl --color rgb -d 16 -q 100

# 限制批处理占用，遇到已生成的文件就跳过
.\AWJ.com -i .\photos -o .\avif -t 6 --memory 4GiB --collision skip --log
```

`-o` 接收目录，`-m` 控制文件名。省略它们时，程序在源图旁沿用原名，遇到重名就追加序号。`--collision` 还可以选 `overwrite`、`time` 或 `random`。`--log` 在输出目录下写入 `log/awj.log` 和 `log/summery.csv`。

## AVIF Grid 大图

普通任务结束后，AWJ 依次处理 Grid 图片。分块从左到右、从上到下编码，每块使用 `--threads` 指定的线程额度。手动 `--memory` 优先于 `--unlock-memory-limit`。解码、缩放等前置阶段超限时会直接报错。

| 参数 | 行为 |
| --- | --- |
| `--disk-spill auto` | 默认值。完整 YUV 分配超过预算，或转换、分块编码遇到可恢复的内存不足时暂存。 |
| `--disk-spill deny` | 禁止暂存，内存不足时报错。 |
| `--disk-spill force` | 直接分段写盘，避免同时保留整图 RGB 与 YUV。 |

暂存优先使用程序同目录的 `.temp`，写入失败时改用系统临时目录。文件在关闭时回收。48000×32000 的 10 位 4:4:4 图像无透明通道时约需 8.58 GiB 磁盘空间。单个分块及编码器仍须能放入内存。日志中的 `libavif-grid-disk` 表示使用了暂存。

## 画质和色彩

| `-f` | 默认质量 | `--color`，首项为默认值 | `-d` 可选位深 |
| --- | ---: | --- | --- |
| `avif` | 70 | `yuv`、`source`、`rgb` | 自动、10、12、8 |
| `webp` | 95 | 固定 | 固定 8 位 |
| `jxl` | 85 | `xyb`、`source`、`rgb` | 自动、10、12、8、14、16 |
| `jpg` | 90 | `yuv`、`source`、`xyb` | 固定 8 位 |
| `png` | 100 | 固定 | 自动、8、16 |

- `-q` 和 `--visual-quality` 只接受正整数。超过 100 按 100 处理，`0`、`0.9`、`q90` 和 `1e2` 都会报错。视觉质量优先于普通质量，需要反复试编码。没有这个需求时省略它。
- `-q 100` 对 AVIF、WebP、PNG 和 JXL RGB 表示无损编码转换后的像素。JPG 始终有损。JXL 的 XYB 在质量 100 时使用 distance 0.05。
- `--color source` 尽量沿用原图的颜色表示，无法沿用时选择目标格式默认值。YUV 的 `--chroma auto` 跟随已知采样。文字截图可以试 `444`，照片可以试 `420`。`400` 仅用于 AVIF 灰度图。
- `--gainmap` 默认 `auto-1/16`。要给单层 HDR 的 AVIF 或 JXL 增加 SDR 呈现，可以用 `force-1/4`。另见[七种模式和尺寸对照](hdr.md)。
- `--speed` 越大越快，可填 0 到 10。默认 AVIF 为 5，WebP 为 4，JXL 为 6。JPG 和 PNG 不需要填写。

## 从旧版迁移

升级前备份程序旁的 `AWJ.jsonc` 和 `preset/`。如果平时只用图形界面的默认设置，可以跳过脚本迁移。已有脚本请按用途检查下面几项。

| 以前用到的选项 | 现在怎么写 |
| --- | --- |
| `--jpeg-xyb` | `-f jpg --color xyb`。普通 JPG 默认使用 YUV |
| `--jpeg-hdr`、`--jpg-hdr` | 自动保留 HDR 用 `--gainmap auto-1/16`，只要 SDR JPG 用 `--gainmap off` |
| `--avif-color-representation` | `--color yuv`、`--color rgb` 或 `--color source` |
| `--sampling`、`--444` | `--chroma 444` 等 |
| `--bit-depth` | `-d 10` 或 `--depth 10` |
| `--summary` | `--log` 同时写日志和 CSV |
| `--jobs` | 用 `-t` 给所有任务设置线程总预算，文件并发数由程序安排 |

旧拼写直接传给命令行会报错。加载预设时，程序会清理无法识别的选项和附属值。请对照备份把仍需保留的行为写成新参数，特别是颜色和增益图。

### 预设里加参数

```powershell
.\AWJ.com --list-presets
.\AWJ.com -i .\photos -o .\web --preset "网站配图"
```

先在界面里保存预设，再用文本编辑器打开相应的 JSONC 文件。例如，只修改下面两个字段，原有的 `formats` 等字段照留。

```json
{
  "cli_args_high_priority": ["--quality", "90"],
  "cli_args_low_priority": ["--timeout", "30"]
}
```

这样会强制质量为 90，未指定超时时用 30 分钟。优先级从高到低依次为高优先级参数、界面或本次命令行指定值、预设的 `formats`、低优先级参数、程序默认值。高优先级也能改变删除源文件等行为，导入别人的预设前请先检查。

选项和值分成两个字符串，包含空格的路径仍写作一个字符串。每组最多 256 项，每项最多 4096 字节，每组总共最多 16 KiB。预设只接收转换参数，不执行脚本或外部程序。

## AVIF 的 AOM 参数

静态和动画 AVIF 都接受 `--aom-params`。键值用等号连接，多项用冒号分隔。用 libaom 的完整选项名，省略前导 `--`。下面的命令把局部量化强度调回 100，并指定 64×64 超块。

```powershell
.\AWJ.com -i .\photo.png -o .\out -f avif --aom-params "sb-size=64:deltaq-strength=100"
```

JSONC 预设可以只在 `formats.avif` 对象中增加以下字段。界面加载和保存预设时会保留它，编码时自动应用。

```json
{
  "formats": {
    "avif": { "aom_params": "sb-size=64:deltaq-strength=150" }
  }
}
```

- 也可以在上面的两个预设参数数组中使用 `--aom-params`。按预设优先级逐键合并，同一层重复指定的键取最后一次。显式 AWJ 设置（例如 `--speed`）优先于对应的透传参数（`cpu-used`），透传参数优先于可调的默认值。
- 透传设置统一用于颜色、透明通道和 HDR 增益图，不接受通道前缀。仅有损静态 AVIF 默认设置 `deltaq-strength=125`。动画沿用原有调优。参数是否起作用取决于各通道的编码模式。
- `deltaq-strength=125` 在 `deltaq-mode=4` 或 `6` 下把局部量化调整强度设为基准的 125%，不代表画质或体积提高 25%。`delta-lf-mode=1` 在当前版本的 libaom 中可能导致大图编码崩溃。AWJ 会跳过该项并给出警告。
- 默认 IQ 的方差增强要求 64×64 超块。单传 `sb-size=128` 会收到警告，其他兼容项照常生效。要使用 128×128，可传 `deltaq-mode=0:sb-size=128`，这会关闭方差增强和依赖局部量化的滤波调整。
- 无损直通直接复制原码流。重新编码时保留无损约束。与输出配置冲突的项会被忽略并警告，非法键值会报错。只接受当前 libaom 支持的标量编码选项，禁止外部文件和多遍日志选项。
- 静态和动画 AVIF 从 RGB 降采样到 4:2:0 时默认使用 SharpYUV。4:4:4、4:2:2 和原生 YUV 直传跳过这一步。静态图需要解除 Alpha 预乘，或图像使用不支持的传递特性时，沿用常规转换。

## 渐进显示

给静态 AVIF 增加 `--avif-progressive`，支持渐进显示的查看器就能先显示一张预览。首层宽高各为一半，颜色质量为 10，最后一层使用完整输出尺寸和指定质量。目标质量至少为 10。旧查看器可能只能显示最终图，也可能无法打开，请先在目标设备上试一张。

```powershell
.\AWJ.com -i .\photo.png -o .\preview --avif-progressive
.\AWJ.com -i .\photo.png -o .\layers --avif-layers 3 --avif-layer-scale 1:1/4 --avif-layer-quality 1:10 --avif-layer-scale 2:1/2 --avif-layer-quality 2:35
```

手动模式支持 2 到 4 层，序号从 1 开始。示例中第一层宽高各为最终尺寸的 1/4，第二层为 1/2，第三层为完整尺寸。指定绝对尺寸可用 `--avif-layer-size 1:640x480`，透明通道质量可用 `--avif-layer-alpha-quality 1:80`。同一层只能指定尺寸或比例中的一个。各层尺寸不能递减，最后一层必须与输出尺寸一致。

自动渐进和手动分层只能选一种。增益图、多帧动画和 AVIF Grid 不能和渐进编码一起用。日志中的 `avif_layer_count` 和 `avif_layer_trace` 可以用来核对分层计划。

## 单帧 scRGB 管道

以下示例使用支持原样传递二进制数据的 PowerShell 7.4 或更高版本。第二条假设源图为 2560 × 1600，尺寸必须与实际帧一致。

```powershell
.\AWJ.com -i .\scene.jxr --stdout-scrgb > frame.raw
.\AWJ.com -i .\scene.jxr --stdout-scrgb | .\AWJ.com --stdin-scrgb 2560x1600 --in-range hdr -f avif -o - > scene.avif
.\AWJ.com -i .\scene.avif --stdout-scrgb --out-range sdr > preview.raw
```

- 数据按行紧密排列，每个像素 8 字节，依次是小端 RGBA FP16。使用线性 BT.709，Alpha 非预乘。无文件头或行填充，2560 × 1600 的一帧正好 32,768,000 字节。
- 写完一帧要关闭输入。截断和尾随字节都会报错。`--stdout-scrgb` 输出裸帧，`-o -` 输出所选格式的编码结果。二进制输出时，诊断写入标准错误。连续帧用 SDK 的 [awj-stream](sdk.md)。
- `--in-range` 和 `--out-range` 仅用于这条管道，可取 `auto`、`sdr`、`hdr`。自动输入先看图片信息，再尝试检测主显示器状态，无法判断时按 SDR 处理。裸帧没有元数据，已知输入范围时请显式指定。自动输出跟随输入。
- scRGB 的 1.0 对应 80 nit，HDR 参考白 203 nit 对应 2.5375。HDR 输出保留有效负分量和高光。转 SDR 时优先使用源图自带的 SDR 呈现，缺少时做色调映射。
