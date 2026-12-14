# AWJimage

[**Download for Windows or Linux**](https://github.com/Dominic485649/AWJimage/releases) · [User guide](docs/guide.en.md) · [Command line](docs/cli.en.md) · [Changelog](CHANGELOG.en.md) · [简体中文](README.md)

**AWJimage converts batches of images on your computer.** Drop in a few photos or an entire folder, choose an output format, and click **Start converting**. Save as AVIF, WebP, JXL, JPG or PNG. You can also turn an HDR screenshot into a JPG that looks right on an ordinary SDR screen.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/en-queue-dark.png">
  <img src="docs/images/en-queue-light.png" width="100%" alt="Six photos from a camping trip, in several formats, queued for conversion to AVIF">
</picture>

## First run

| System | What to download |
| --- | --- |
| **Windows x64** | Extract `AWJ_Win.7z` and open `AWJ.exe`. Keep `AWJ.com` beside it for background conversions and the CLI. Requires Windows 10 or later and an AVX2 CPU. |
| **Linux x64** | Extract `AWJ_Linux.7z` and run `./AWJ`. Requires x86-64-v3, glibc 2.39 or later, fontconfig, FreeType and libstdc++. The desktop app supports X11 and Wayland. |

Start with a handful of representative images and a separate output folder. Try the defaults of **AVIF, quality 70, speed 5**. Compare file sizes in the queue and double-click a finished row to open the result.

AWJ keeps your originals and adds `(1)`, `(2)` and so on to avoid name collisions. To pick up where you left off, choose **Skip** under **On conflict**, as shown above.

AWJ reads AVIF, HEIC/HEIF, JPG, PNG, WebP, JXL, BMP, GIF, TIFF and camera RAW files. Windows also reads JXR. Choose AVIF or WebP to keep animation. JPG, PNG and JXL take the first frame.

## One HDR screenshot, two kinds of screen

This screenshot from *Stray* started out as a **16.5 MiB** JXR. The **921 KiB** JPG below is still 2560 × 1600. Open the image to try the file yourself.

[![The cat asleep by the street musician in Stray, with a warm pool of light on the shutter.](docs/images/stray-hdr.jpg)](docs/images/stray-hdr.jpg)

An ordinary viewer shows the SDR base image. A viewer that supports HDR gain maps can bring back the bright highlights on an HDR screen. The browser preview may only show SDR.

We used JPG quality 90, YUV and the default **1/16 gain map**. A full-size map added about 351 KiB to this file. [See the four sizes side by side](docs/hdr.en.md).

<details>
<summary><strong>Show the JPG settings</strong> · Where do I choose XYB and a gain map?</summary>

Open Parameters and set Edit format to JPG. The example shows XYB, which needs a viewer that honors the embedded ICC profile. For sharing, start with the default YUV.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/en-jpg-dark.png">
  <img src="docs/images/en-jpg-light.png" width="100%" alt="JPG settings with quality 90, XYB color and the default automatic 1/16 gain map">
</picture>

</details>

## Repeating a job

Save your settings as a preset and pick it in the queue next time. You can also start conversions from the file manager in Windows Explorer, Nautilus or Thunar.

In PowerShell, run these commands from the extracted folder.

```powershell
# Convert a whole folder to AVIF and skip files that already exist
.\AWJ.com -i .\photos -o .\avif --collision skip

# Make a JPG with a gain map from an HDR screenshot
.\AWJ.com -i .\scene.jxr -o .\share -f jpg

# Browse all options and examples
.\AWJ.com --help-all
```

On Linux, try `./AWJ -i ./photos -o ./avif --collision skip`. Use `-h` for just the common options.

**Upgrading from 1.4 or earlier?** If you use scripts or custom presets, back up `preset/` and check the [option changes](docs/cli.en.md#upgrading-scripts-and-presets) first.

## More

[Resizing, bit depth and alpha](docs/guide.en.md) · [scRGB pipes](docs/cli.en.md#single-frame-scrgb) · [C ABI SDK (Chinese)](docs/sdk.md) · [Build](CONTRIBUTING.md) · [Packaging](docs/release.en.md) · [Update security](docs/update-security.en.md)

[Report a problem](https://github.com/Dominic485649/AWJimage/issues) with your operating system, AWJ version, conversion settings and error message. You can also join the [QQ group](https://qm.qq.com/q/Wt4Ssh1igi).

[AGPL-3.0](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.txt)
