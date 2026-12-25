# AWJ command line

[Home](../README.en.md) · [User guide](guide.en.md) · [HDR and gain maps](hdr.en.md) · [中文](cli.md)

Open PowerShell in the extracted folder. On Linux, replace `.\AWJ.com` with `./AWJ` and use forward slashes in paths. On Windows, open `AWJ.exe` without arguments to start the desktop app.

```powershell
.\AWJ.com -h
.\AWJ.com --help-all --lang en
.\AWJ.com --version
```

`-h` lists common options. `--help-all` adds advanced flags, limits, filename variables and examples. `--lang auto` follows the system language. Use `en` or `zh` to override it. Set `NO_COLOR` to disable terminal colors. Redirected text, logs and new CSV reports use UTF-8 without a BOM.

## Recipes

```powershell
# Keep the destination outside the input folder
.\AWJ.com -i .\photos -o .\avif

# Halve both dimensions and append _small to each filename
.\AWJ.com -i .\photos -o .\web -f webp -q 90 --resize fixed --scale 50 -m "{name}_small"

# Share an HDR screenshot
.\AWJ.com -i .\scene.jxr -o .\share -f jpg --color yuv --gainmap auto-1/16 --strip

# Keep 16-bit precision when converting a scan to JXL
.\AWJ.com -i .\scan.png -o .\archive -f jxl --color rgb -d 16 -q 100

# Limit resources and skip existing output files
.\AWJ.com -i .\photos -o .\avif -t 6 --memory 4GiB --collision skip --log
```

`-o` takes a directory. `-m` sets the filename pattern. By default AWJ uses the original stem in the input directory and adds a number if needed. Other collision policies include `overwrite`, `time` and `random`. Logs go to `log/awj.log` and `log/summery.csv` under the output directory.

## AVIF Grid

AWJ waits for regular images to finish, then encodes one Grid image at a time. Cells run in row-major order and each receives the full `--threads` budget. Explicit `--memory` takes priority over `--unlock-memory-limit`. Decode and resize must fit before staging can begin.

| Option | Behavior |
| --- | --- |
| `--disk-spill auto` | Default. Stage when the full YUV allocation exceeds the budget or a recoverable allocation failure occurs during conversion or cell encoding. |
| `--disk-spill deny` | Fail on insufficient memory without staging. |
| `--disk-spill force` | Write strips directly to disk to avoid retaining both full RGB and YUV images. |

AWJ tries `.temp` beside the executable first, then the system temporary directory. Files are removed on close. A 48000×32000 10-bit 4:4:4 image without alpha requires about 8.58 GiB of disk space. One cell and its encoder must still fit in memory. Look for `libavif-grid-disk` in the log.

## Quality and color

| `-f` | Default quality | `--color`, default first | Bit depth with `-d` |
| --- | ---: | --- | --- |
| `avif` | 70 | `yuv`, `source`, `rgb` | Auto, 10, 12, 8 |
| `webp` | 95 | Fixed | 8 |
| `jxl` | 85 | `xyb`, `source`, `rgb` | Auto, 10, 12, 8, 14, 16 |
| `jpg` | 90 | `yuv`, `source`, `xyb` | 8 |
| `png` | 100 | Fixed | Auto, 8, 16 |

- `-q` and `--visual-quality` take positive integers. Values over 100 become 100. AWJ rejects `0`, `0.9`, `q90` and `1e2`. Visual quality overrides ordinary quality and runs several trial encodes.
- `-q 100` encodes the converted pixels losslessly for AVIF, WebP, PNG and JXL RGB. JPG is lossy at every setting. JXL XYB uses distance 0.05 at 100.
- `--color source` follows a compatible input and falls back to the output format's default. For YUV, `--chroma auto` follows known source sampling. Try `444` for small text or `420` for photos. Only AVIF supports explicit `400` for grayscale output.
- `--gainmap` defaults to `auto-1/16`. To add an SDR rendition to a single HDR image in AVIF or JXL, try `force-1/4`. [Compare all seven choices](hdr.en.md).
- `--speed` runs from 0 to 10. Higher values finish sooner. AVIF defaults to 5, WebP to 4 and JXL to 6. Omit it for JPG and PNG.

## Upgrading scripts and presets

Back up `AWJ.jsonc` and `preset/` beside the application. If you use the built-in desktop defaults, you can skip this table.

| Earlier option | Current usage |
| --- | --- |
| `--jpeg-xyb` | `-f jpg --color xyb`. JPG defaults to YUV. |
| `--jpeg-hdr`, `--jpg-hdr` | Use `--gainmap auto-1/16` for automatic HDR handling or `--gainmap off` for SDR JPG. |
| `--avif-color-representation` | `--color yuv`, `--color rgb` or `--color source` |
| `--sampling`, `--444` | For example, `--chroma 444` |
| `--bit-depth` | `-d 10` or `--depth 10` |
| `--summary` | `--log` writes both a text log and a CSV report. |
| `--jobs` | `-t` sets a shared thread budget. AWJ schedules the files. |

Unknown options fail on the command line. Loading a preset removes unknown options and their values. Check the backup for settings you need to reapply, particularly color and gain maps.

### Adding options to a preset

```powershell
.\AWJ.com --list-presets
.\AWJ.com -i .\photos -o .\web --preset "Web photos"
```

Save a preset in the desktop app, then edit these two fields in its JSONC file. Keep the existing `formats` and other fields.

```json
{
  "cli_args_high_priority": ["--quality", "90"],
  "cli_args_low_priority": ["--timeout", "30"]
}
```

This forces quality 90 and supplies a 30-minute timeout when none is set. Priority runs from high-priority arguments through explicit UI or CLI options, `formats`, low-priority arguments and finally program defaults. Review presets from others, since high-priority options can also affect source deletion.

Put each flag and its value in separate strings. Keep a path containing spaces in one string. Each list allows 256 entries, 4096 bytes per entry and 16 KiB in total. Presets accept conversion options and cannot execute shell commands.

## AOM options for AVIF

Use `--aom-params` for still or animated AVIF. Separate key-value pairs with colons and omit the leading `--` on libaom names.

```powershell
.\AWJ.com -i .\photo.png -o .\out -f avif --aom-params "sb-size=64:deltaq-strength=100"
```

In JSONC presets, set `formats.avif.aom_params` to the same string. The GUI applies and preserves the field. Both preset argument arrays also accept `--aom-params`. AWJ merges individual keys in preset priority order. The last value wins within a layer. Explicit AWJ options such as `--speed` take priority over their AOM counterparts such as `cpu-used`. AOM options override adjustable defaults.

- Options apply to color, alpha and HDR gain maps together. Omit channel prefixes. Lossy stills default to `deltaq-strength=125`. Animations keep their existing tuning. Each channel's encoding mode determines which settings take effect.
- `deltaq-strength=125` scales local quantization adjustments to 125% of the baseline in `deltaq-mode=4` or `6`. It does not predict a percentage change in quality or file size. `delta-lf-mode=1` can crash the bundled libaom on large images. AWJ skips this setting and issues a warning.
- Default IQ tuning uses Variance Boost, which requires 64×64 superblocks. AWJ warns and skips a conflicting `sb-size=128`. To use 128×128 blocks, pass `deltaq-mode=0:sb-size=128`, which disables Variance Boost and local filter adjustments that depend on delta Q.
- Lossless stream copy bypasses encoding. Re-encoding preserves lossless constraints. AWJ warns about conflicting options and rejects invalid keys, invalid values, external files and pass logs. Use scalar options supported by the bundled libaom.
- RGB to 4:2:0 conversion uses SharpYUV by default for stills and animations. It is skipped for 4:4:4, 4:2:2 and direct YUV input without conversion. Stills that require alpha unpremultiplication and images with unsupported transfer characteristics use regular conversion.

## Progressive AVIF

Use `--avif-progressive` to show a preview before a still AVIF finishes loading. The preview has half the width and height and a color quality of 10. The final image uses the full output size and requested quality. Choose quality 10 or higher. Test your viewer first. Some display only the final layer or fail to open progressive files.

```powershell
.\AWJ.com -i .\photo.png -o .\preview --avif-progressive
.\AWJ.com -i .\photo.png -o .\layers --avif-layers 3 --avif-layer-scale 1:1/4 --avif-layer-quality 1:10 --avif-layer-scale 2:1/2 --avif-layer-quality 2:35
```

Manual mode supports two to four layers, numbered from 1. Here the dimensions progress from one quarter to one half to full size. Set absolute dimensions with `--avif-layer-size 1:640x480` or alpha quality with `--avif-layer-alpha-quality 1:80`. Pick size or scale per layer. Dimensions cannot decrease, and the last layer must match the output.

Choose automatic or manual layers. Progressive encoding cannot be combined with gain maps, animation or AVIF Grid. Check `avif_layer_count` and `avif_layer_trace` in the log.

## Single-frame scRGB

Use PowerShell 7.4 or later for binary redirection. The second command assumes the input is exactly 2560 × 1600.

```powershell
.\AWJ.com -i .\scene.jxr --stdout-scrgb > frame.raw
.\AWJ.com -i .\scene.jxr --stdout-scrgb | .\AWJ.com --stdin-scrgb 2560x1600 --in-range hdr -f avif -o - > scene.avif
.\AWJ.com -i .\scene.avif --stdout-scrgb --out-range sdr > preview.raw
```

- Frames contain tightly packed little-endian RGBA FP16, linear BT.709 with straight alpha. No headers or row padding. At 8 bytes per pixel, a 2560 × 1600 frame takes exactly 32,768,000 bytes.
- Close the input after one frame. Truncation and trailing bytes are errors. `--stdout-scrgb` writes raw pixels. `-o -` writes an encoded file. Diagnostics go to stderr in either binary mode. For multiple frames see the SDK's [awj-stream](sdk.md).
- `--in-range` and `--out-range` apply to scRGB pipes. Choose `auto`, `sdr` or `hdr`. Automatic input uses image information, then the primary display state, falling back to SDR. Set the range explicitly for raw pixels when known. Automatic output follows the input.
- In scRGB, 1.0 means 80 nits. HDR reference white at 203 nits is 2.5375. HDR output preserves valid negative values and highlights. SDR output uses the source SDR rendition where possible and otherwise applies tone mapping.
