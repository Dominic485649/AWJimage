# Working with a batch

[Home](../README.en.md) · [HDR and gain maps](hdr.en.md) · [Command line](cli.en.md) · [中文](guide.md)

## Try a few files first

Drag a few photos or screenshots into the queue. Pick a separate output folder and run the default AVIF preset at quality 70 and speed 5. Double-click a finished row to open the converted image. Check hair and foliage in photos and the edges of small colored text in screenshots.

If the results look good, drop in the rest of the folder. The queue shows the original and output sizes side by side. Drag a column divider to resize it or right-click a heading to hide a column. To redo a file, drag it in again when the current batch finishes.

## Quality and format

| Use case | Try | A useful adjustment |
| --- | --- | --- |
| Photo library | AVIF, quality 70 | Lower speed to spend more time compressing each picture |
| Lots of web images | WebP, quality 95 | Supports animation and transparency. Output is 8-bit SDR |
| Sharing with unknown viewers | JPG, quality 90, YUV | Turn gain maps off for SDR only. JPG cannot store transparency |
| Screenshots and icons | PNG, quality 100 | Try AVIF with 444 if you want smaller files. Check small lettering |
| High bit depth images | JXL, RGB(A), quality 100 | Match the bit depth to the source. For photos, try the default XYB at quality 85 |

**Quality 100** can store the pixels sent to the encoder losslessly in AVIF, WebP, PNG and JXL RGB(A). Resizing, changing bit depth, chroma subsampling and conversion to SDR can all change the pixels beforehand. JPG is always lossy. JXL in XYB mode uses distance 0.05 at 100.

Enter a positive integer. AWJ caps values above 100. Leave visual quality blank for ordinary encoding. If you want a similar visual result across very different photos, try visual quality 50 on a few images first. AWJ runs several trial encodes, so the batch will take longer.

### Keeping the original JPG

Select JXL, enable lossless JPG conversion, choose 8-bit output, preserve metadata and leave the dimensions unchanged. For eligible files AWJ preserves the original JPEG bitstream. Use a tool with JPEG reconstruction support to restore it. If the originals matter, restore a sample and compare file hashes before archiving a whole folder.

### Gradients, lettering and transparency

- Try AVIF at 10 bits for gradients. AVIF offers 8, 10 and 12 bits. JXL also offers 14 and 16. PNG defaults to 8 for SDR and 16 for HDR.
- Following the source keeps a compatible color representation. If unavailable, AVIF and JPG use YUV. JXL uses XYB.
- 444 keeps fine color detail. 422 halves the horizontal chroma resolution. 420 halves it in both directions. Automatic YUV subsampling keeps known source sampling and uses 420 with neutral chroma for grayscale sources. AVIF also offers explicit grayscale with 400.
- Auto alpha retains transparency where it is actually used. Choose PNG, WebP, AVIF or JXL for a transparent background.

## Resizing and animation

For half-size images, use fixed mode and enter only a percentage of 50. For square thumbnails, enter a fixed width and height such as 1080 × 1080. The image fits inside the canvas with centered padding. Padding is transparent where alpha is retained and black otherwise.

When combining dimensions or percentages, upscale takes the largest calculated ratio and downscale the smallest. Both can enlarge an image if the requested sizes exceed the original.

GIF, APNG, animated WebP and AVIF sequences can keep timing, looping and transparency in AVIF or WebP output. Still formats use the first frame. For animation, leave visual quality blank and set ordinary quality. [Progressive AVIF](cli.en.md#progressive-avif) shows successive previews of a single still image.

## Presets and files

Save your settings as a named preset, then select the format and preset in the queue. AWJ remembers the last user preset. Switch back to the built-in defaults to clear the selection. You can also add conversions to the file manager's context menu.

Settings live in `AWJ.jsonc` next to the executable. User presets live in `preset/`. Back up both before upgrading, especially if you add CLI options by hand. [Review the migration table](cli.en.md#upgrading-scripts-and-presets).

- With no output directory, files go beside their originals. `{name}` keeps the stem. `{name}_{index}` adds a number. By default existing files get a numbered sibling.
- Enable logging to write `log/awj.log` and `log/summery.csv` under the output directory. The spelling of `summery.csv` matches the actual file.
- Source deletion is off by default. If enabled, AWJ tries to move each original to the recycle bin as soon as that output has been written. Failed, canceled and skipped conversions keep their originals. If the recycle bin is unavailable, the source stays in place.

## Leaving room for other apps

Leave threads blank for automatic scheduling. A manual value limits the whole batch. Auto memory uses the smaller of 80% of total RAM and 50% of currently available RAM. This estimate controls concurrency. Actual usage can exceed it.

For large AVIF Grid jobs, open Resource limits and choose Auto, Deny or Force under Disk staging. Force writes strips immediately. Make sure the application drive or the system temporary directory has enough space. Clear the manual memory field to use the automatic budget or the session override. Lifting the memory budget in Settings lasts for the current session. Physical memory and decoder limits still apply.

On Windows, VSync is on by default. If windowed VRR is enabled in the driver, try it for one session in PowerShell 7.4 or later.

```powershell
Start-Process .\AWJ.exe -Environment @{ AWJ_DX12_VRR = '1' }
```
