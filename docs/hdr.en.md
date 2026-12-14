# Sharing one image with SDR and HDR screens

[Home](../README.en.md) · [User guide](guide.en.md) · [Command line](cli.en.md) · [中文](hdr.md)

For a game screenshot, start with **JPG, YUV and Auto · 1/16**. Ordinary viewers display the SDR base. A viewer that supports HDR gain maps can use the extra brightness information to bring out highlights on an HDR screen.

![The cat asleep beside the street musician in Stray.](images/stray-hdr.jpg)

[Open the actual HDR JPG](images/stray-hdr.jpg) to try it. Web previews and copies saved from chat apps may only show SDR. This screenshot from *Stray* illustrates a conversion.

## Why is the default map so small?

The main image carries the fine detail. The gain map tells the viewer how much to adjust brightness across the image. Across a wall or an open sky, the adjustments often change gradually.

**1/16 is a pixel count.** The original JXR measured 2560 × 1600. We kept those dimensions, set JPG quality to 90, used YUV and stripped optional metadata. Only the gain map setting changed.

| Setting | Map dimensions | JPG size | Approx. change from default |
| --- | --- | ---: | ---: |
| Off, SDR only | None | 837 KiB | −84 KiB |
| Auto · 1/16 | 640 × 400 | 921 KiB | — |
| Auto · 1/4 | 1280 × 800 | 1,097 KiB | +176 KiB |
| Auto · Full | 2560 × 1600 | 1,271 KiB | +351 KiB |

A full-size map added about 38% for this particular image. Inspect small bright signs, sunlight through leaves, or a window against a dark wall. If the change in brightness looks too abrupt, try 1/4 or full size. If the image itself looks blurry, check the resize and quality settings first.

## Which files get a map?

| Mode | JPG | AVIF and JXL |
| --- | --- | --- |
| Off | Use the original SDR rendition if available. Otherwise tone-map HDR to SDR | Prefer HDR and keep one image |
| Auto | Add a gain map to the SDR base for HDR inputs | Keep both renditions when available. Single HDR stays single |
| Force | Store HDR using an SDR base and a gain map | Store SDR using an HDR base and a gain map. Generate SDR when only HDR is available |

Auto leaves SDR-only sources in SDR. Force reports an error and skips SDR-only inputs. It recalculates the map for images that already include both renditions. Map dimensions follow the final image after resizing.

For a single HDR input, **Auto · Full** still gives a single HDR AVIF. Choose **Force · Full** to include both renditions.

| Pixel count | Auto | Force |
| --- | --- | --- |
| 1/16 | `auto-1/16` | `force-1/16` |
| 1/4 | `auto-1/4` | `force-1/4` |
| Full | `auto-full` | `force-full` |

Use `--gainmap off` for one rendition. These commands produce a shareable JPG and an AVIF with an SDR rendition.

```powershell
.\AWJ.com -i .\scene.jxr -o .\share -f jpg --color yuv --gainmap auto-1/16 -q 90 --strip
.\AWJ.com -i .\scene.jxr -o .\archive -f avif --gainmap force-1/4
```

## Why do colors look wrong in some XYB viewers?

Choose JPG in Parameters, then select XYB under Color representation. AWJ uses JPEGli and embeds an ICC profile. The `gbrp` value printed by `ffprobe` describes the layout of the decoded pixels. Check the embedded profile, such as AWJ's `XYB_Per`, to identify XYB.

**HDR with XYB is experimental.** Viewers must apply the ICC profile before the gain map. A missing profile, a different processing order or a stripped second image can affect the result. Try reopening the original output in AWJ and compare it with the default YUV setting.
