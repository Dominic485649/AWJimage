# AWJimage

[**下载 Windows / Linux 版**](https://github.com/Dominic485649/AWJimage/releases)　·　[使用指南](docs/guide.md)　·　[命令行](docs/cli.md)　·　[更新日志](CHANGELOG.md)　·　[English](README.en.md)

**AWJimage 是一个在本机批量转换图片的工具。** 把照片、截图或者整个文件夹拖进来，选好格式，点「开始转换」。可以转成 AVIF、WebP、JXL、JPG 和 PNG，也能把 HDR 截图存成在普通屏幕上就能看的 JPG。

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/zh-queue-dark.png">
  <img src="docs/images/zh-queue-light.png" width="100%" alt="AWJimage 编码队列。把六张不同格式的露营照片放进同一个队列，准备转成 AVIF">
</picture>

## 第一次用

| 系统 | 下载后怎么打开 |
| --- | --- |
| **Windows x64** | 解压 `AWJ_Win.7z`，双击 `AWJ.exe`。同目录的 `AWJ.com` 负责命令行和后台转换，两个文件放在一起。需要 Windows 10 或更新版本，CPU 支持 AVX2 |
| **Linux x64** | 解压 `AWJ_Linux.7z`，运行 `./AWJ`。需要 x86-64-v3、glibc 2.39 或更新版本、fontconfig、FreeType 和 libstdc++。图形界面支持 X11 和 Wayland |

第一次建议挑三五张有代表性的图，另选一个输出目录。用默认的 **AVIF，质量 70，速度 5** 跑一遍。转完看队列里的文件大小，双击成功的那一行就能打开成品。

源文件默认保留。遇到同名文件，程序会在文件名后面加上 `(1)`、`(2)`。想接着上次的进度转，把「重复处理」改成「跳过」，就像上图这样。

可以直接读入 AVIF、HEIC/HEIF、JPG、PNG、WebP、JXL、BMP、GIF、TIFF 和相机 RAW。Windows 还支持 JXR。动图转 AVIF 或 WebP 可以保留动画，转 JPG、PNG 或 JXL 只取首帧。

## 一张 HDR 截图，发给两种屏幕

下面这张《Stray》截图原来是 **16.5 MiB** 的 JXR。用 AWJ 转成 JPG，保留 2560 × 1600 的原尺寸，文件是 **921 KiB**。点开图片可以拿到这个 JPG，自己试试。

[![《Stray》游戏截图。猫趴在街边乐手脚下，卷帘门上有一片橙色灯光。](docs/images/stray-hdr.jpg)](docs/images/stray-hdr.jpg)

普通屏幕上看到的是 SDR 底图。在支持增益图的看图软件和 HDR 屏幕上，同一份文件还能还原灯光里的高亮细节。网页预览可能只显示 SDR。

这张图用的是 JPG 质量 90、YUV 和默认的 **1/16 增益图**。把增益图改成全尺寸，文件会增加约 351 KiB。想看看这 351 KiB 花在哪儿，可以读[增益图大小怎么选](docs/hdr.md)。

<details>
<summary><strong>展开看参数页</strong>　JPG 的 XYB 和 HDR 增益图在哪里调？</summary>

在「参数设置」里把「编辑格式」切换到 JPG。下图演示如何选 XYB。它需要看图软件正确处理 ICC，发给别人时建议先用默认的 YUV。

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/zh-jpg-dark.png">
  <img src="docs/images/zh-jpg-light.png" width="100%" alt="JPG 参数设置，质量 90，颜色表示选中 XYB，HDR 增益图为自动 1/16">
</picture>

</details>

## 经常做同一件事

可以把设置存成预设，下次在队列里直接选。Windows 资源管理器以及 Linux 的 Nautilus 和 Thunar 也能从右键菜单发起转换。

写脚本时，Windows 在解压目录打开 PowerShell 就能用下面的命令。

```powershell
# 把整个目录转成 AVIF，跳过已经生成的文件
.\AWJ.com -i .\photos -o .\avif --collision skip

# 把一张 HDR 截图转成带增益图的 JPG
.\AWJ.com -i .\scene.jxr -o .\share -f jpg

# 浏览所有选项和示例
.\AWJ.com --help-all
```

Linux 用 `./AWJ -i ./photos -o ./avif --collision skip`。只想查常用参数时，输入 `-h` 就够了。

**从 1.4 或更早版本升级**，如果用过自定义命令或手写预设，请先备份 `preset/`，再看[参数迁移对照](docs/cli.md#从旧版迁移)。旧选项不再通用。

## 更多

[缩放、位深与透明度](docs/guide.md) · [scRGB 管道](docs/cli.md#单帧-scrgb-管道) · [C ABI SDK](docs/sdk.md) · [编译](CONTRIBUTING.md) · [打包](docs/release.md) · [更新安全](docs/update-security.md)

遇到问题可以[提一个 Issue](https://github.com/Dominic485649/AWJimage/issues)，附上系统、AWJ 版本、转换设置和报错会更容易复现。也可以来 [QQ 群](https://qm.qq.com/q/Wt4Ssh1igi) 聊聊。

[AGPL-3.0](LICENSE) · [第三方组件许可](THIRD_PARTY_NOTICES.txt)
