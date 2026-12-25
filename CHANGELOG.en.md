# Changelog

## 1.5.5 - 2026-12-24

### AVIF encoding

- Lossy AVIF stills now default to `deltaq-strength=125`. Use `--aom-params "deltaq-strength=100"` to retain the previous strength.
- Stills and animations now use SharpYUV by default when converting RGB to 4:2:0. This step is skipped for 4:4:4, 4:2:2 and direct YUV input.
- The CLI, SDK and JSONC presets now accept AOM options. The GUI applies them when loading a preset. Explicit AWJ options take priority, and AWJ warns when it skips conflicting settings.

## 1.5.4 - 2026-12-23

### Encode queue

- Use **Filter** to select one or more input file extensions. **Start converting** and **Retry failed** apply only to the selected formats. Hidden files stay in the queue and reappear when you select their formats again.
- The filter lists the formats in the queue and selects all of them by default. **JPG** includes both `.jpg` and `.jpeg`. The selection is locked during conversion and retries.
- Right-click the table header and enable **Extension** under **Show columns** to see the original file extension alongside the full file name. The column is hidden by default.

## 1.5.3 - 2026-12-21

### Large images and resource limits

- AVIF Grid jobs run after regular images. Each cell gets the full thread budget and finishes before the next starts.
- Disk staging supports Auto, Deny and Force. AWJ converts YUV in strips, reads back one cell at a time and removes temporary files on close.
- Manual limits take priority over lifting the automatic budget. Decode failures still stop the job. Single-use conversions release input pixels earlier in AVIF, WebP, JXL, JPG and PNG.
- Includes the SDK interfaces and tests from 1.5.2 with ABI 1.

## 1.5.2 - 2026-12-20

### Local SDK build

- The Windows, Linux and HarmonyOS SDKs now share CLI conversion options, batch processing, presets and scRGB pipes. ABI 1 remains compatible.
- Added ordinary JPEG input, reversible JPEG to JXL conversion, still image selection and 14-bit JXL output.
- This version is for local integration only. The next update will use 1.5.3.

## 1.5.1 - 2026-12-14

### HDR images

- Fixed blue and green patches in shadows that some viewers showed when opening XYB JPGs with HDR gain maps. If you see these patches in a file converted with 1.5.0, convert it again from the original image.

### Interface

- Moved “System default” to the top of the language list. Your current selection stays the same.
- Aligned the description for lossless JPG conversion with the other options in JXL settings.

## 1.5.0 - 2026-12-14

### HDR images

- Fixed a failure when saving HDR images as JPG with XYB enabled. AWJ now embeds the XYB ICC profile and recognizes it when you reopen the file.
- Choose a gain map with 1/16 of the main image's pixel count (the default), 1/4, or the full resolution. For a single HDR input, JPG gets an SDR base and a gain map. AVIF and JXL keep a single HDR image by default.
- With gain maps off, JPG uses the original SDR rendition when available. AVIF and JXL prefer HDR.

### Settings

- Choose YUV or XYB for JPG and XYB or RGB(A) for JXL under Color representation, or follow the source. The bit depth list shows only the choices available for the format.
- Quality and visual quality take positive integers. A value of 1 now stays at 1. Values above 100 are capped at 100. Inline hints explain defaults and when to change them.
- The desktop app and CLI follow the system language by default, using Chinese on Chinese systems and English elsewhere.

### Command line and presets

- Use `-h` for common options and `--help-all` for the full reference and examples. Pipe a single scRGB frame in or out as linear RGBA FP16.
- **Check scripts and back up presets before upgrading.** Use `--color`, `--chroma` and `--gainmap` for color, subsampling and gain maps. Removed options now fail on the command line. Loading an old preset drops unrecognized arguments and their values.
- New logs and CSV reports use UTF-8 without a BOM. AWJ still recognizes reports from earlier versions.

## 1.4.0 - 2026-12-08

### Interface

- Slide the content into place on launch and when switching sidebar pages. It enters from above when moving up the sidebar and from below when moving down.
- Pace interface animations and list scrolling with the display refresh rate. Windows uses Skia with Direct3D 12, and Linux uses Skia with Vulkan. Windows defaults to double-buffered VSync and offers an optional VRR presentation mode. Linux defaults to VSync, and software rendering follows the window's display.
- Dropdowns open and close with matching transition durations, and their scrollbars stay visible for three seconds after scrolling and remain visible while hovered. The sidebar keeps the blue highlight for the current page.
- Move highlights smoothly between items in the queue, dropdowns, and context menus. The queue item context menu opens with an empty selection and uses a blue fill for hover and keyboard navigation.

### Dependencies

- Pin AOM to commit d05298bb on upstream main and use the latest verified stable versions for dependencies with stable releases.

## 1.3.7 - 2026-11-13

### User presets

- Add high- and low-priority CLI arguments to preset JSONC files, allowing conversion options not exposed by the interface to override or supplement visible settings.
- Automatically fill missing fields when loading older presets and retain extra fields as inactive comments. Editing and saving preserve comments and custom CLI arguments.

## 1.3.6 - 2026-11-13

### Changelog interface

- Render headings, lists, emphasis, code and links natively instead of displaying Markdown markers as plain text.
- Show only the latest 10 versions on the changelog page, with consistent language fallback and Windows/Linux presentation. Retain the complete history.

### Encoding queue

- Keep metadata removal, run logging, source deletion and the three timestamp-preservation switches session-only. Do not save or restore them through JSONC; all six start disabled on each launch.
- Remove the repeated log and recycling note at the bottom of the queue while retaining the option descriptions.

### Thread utilization and batch processing

- Add bounded parallel dimension and memory analysis, with cancellation propagated through scanning, hashing and preflight checks.
- Reallocate thread shares at safe decode, resize, preparation and encode boundaries, reclaiming integer remainders and idle tail capacity while retaining the auto reserve policy and explicit thread budget.
- Share CPU and memory admission between ordinary images and AVIF Grid tasks, removing whole-batch type barriers while retaining input order for conflicting outputs.
- Improve budget-aware parallelism in pixel conversion, HDR processing and visual-quality analysis, pass resolved shares to WebP/AVIF animation decoding, and redistribute threads across Grid tail waves.

### Bug fixes

- Refine reservations for whole-input probing, PNG ICC inflation and animation thread workspaces. Retry safely, reduce concurrency or reject work when reservations cannot be obtained.
- Prevent later Grid-wave thread startup failures from re-encoding cells that have already completed.

## 1.3.5 - 2026-11-11

### Feature enhancements and performance improvements

#### Resizing and stage timings

- Optimize Spline36 resizing with cache reuse and multithreading while preserving the original filter and precision. Automatically reduce concurrency and cache use when memory limits require it.
- Show separate decode, resize, preparation, encode and write times in the encoding queue and context-menu conversion window, with actual resize worker counts listed separately. CSV records the same details, and elapsed times remain available when a task is canceled or fails.

#### Encoding queue

- Combine CSV and run-log controls into a single switch for easier log management.
- Make **Append number** the default collision policy, preserving existing outputs with `(1)`, `(2)` and subsequent suffixes.
- Add **Delete source files**, disabled by default. Move each source to the system trash only after its output has been successfully written; retain it if recycling fails.
- Double-click queue images to open their sources before encoding and their actual outputs after success.

#### Visual-quality analysis

- Use the CPU for luma, GMSD and MS-SSIM analysis while retaining quality search and compatibility with existing configurations and presets. The interface continues to support hardware-accelerated and software rendering.

#### Memory controls and parameter hints

- Link input and buffer protection to the memory-limit unlock switch while preserving manual limits. The unlocked state applies only to the current session, and default protection limits scale with physical memory.
- Unify visual-quality description colors, clarify the **Unlimited** dimension hint, and streamline chroma-sampling guidance.

#### Platform delivery

- Starting with this release, the HMOS ARM64/API26 SDK uses formal cross-build release acceptance, retaining compilation, linking, export, license and archive checks. On-device loading and execution are not verified.

### Bug fixes

- Correct resize work being included in decode timings and avoid double-counting nested animation-stage work for more accurate stage timings.
- Correct timing-state updates after cancellation or failed-task retries, preventing stale task events from overwriting current results.
- Fix source-file recycling path handling on Windows and refine memory estimates for certain resizing and multilayer tasks.

## 1.3.4 - 2026-11-07

### What's new

- Improved color reproduction in lossy JXL output, fixing abnormal color fringes around high-contrast edges.
- JXL now automatically selects 10/12/16-bit output from the selected image's effective precision, retaining 16-bit sources and honoring explicit bit-depth settings.

### Platform delivery

Windows/Linux applications and SDKs are delivered as formal releases. The HMOS ARM64/API26 SDK is a cross-build preview without on-device loading or execution validation; see PREVIEW.txt in the package.

## 1.3.3 - 2026-11-07

### Spline36 and unified size controls

- Use Spline36 for physical resizing of static images, animation frames and retained SDR/HDR renditions, preserving downsampling antialiasing, transparent edges, high-bit-depth and FP16 working values.
- Provide automatic, unrestricted, enlarge, shrink and fixed-size modes with width, height, long-edge, short-edge and percentage controls; fixed dimensions and percentage are mutually exclusive, with centered transparent or black padding.
- Retain existing size configurations and presets, and use the same kernel for manually pre-scaled AVIF layers.

### Animation and AVIF layers

- Convert GIF/APNG/WebP/AVIF animations to animated WebP while retaining timing, loops and transparency; use static encoding for single-frame input.
- Add automatic two-layer progressive AVIF and manual 2–4-layer controls for dimensions, scaling ratios, color and alpha quality. Progressive stays off by default and is not exposed in the UI; ordinary single-layer AVIF remains the default.

### Memory and codec updates

- Rewrite phase-based memory planning and refine it after decoding from actual pixels, transparency and sampling to reduce large-image rejections; improve finite-budget reservations and account for retained animation/layer data with CSV diagnostics.
- Update AOM to 3.15.3 and backport pre-scaled layer support to stable libavif 1.4.2.

### Platform delivery

- Align application, SDK and source versions while retaining C ABI v1 and the existing platform optimization and runtime requirements.
- Deliver Windows/Linux applications and SDKs; provide the HMOS ARM64/API26 SDK as a cross-build preview without on-device loading or execution validation. See PREVIEW.txt in the package.

## 1.3.2 - Local candidate

### Encoding and resizing

- Add automatic two-layer progressive AVIF and CLI controls for 2–4 layers with per-layer dimensions, color quality and alpha quality.
- Retain frame timing, loops and transparency in animated WebP; use Lanczos-3 for physical resampling.
- Unify automatic, unrestricted, enlarge, shrink and fixed-size modes, with mutually exclusive fixed dimensions and scale inputs.

### Memory and dependencies

- Rewrite phase-based memory planning, refine from actual pixel planes and decoded alpha, and support exclusive refinement within finite budgets and nonblocking reservation adjustments.
- Account for progressive-layer state and accumulated animation data, with model-version, phase and reservation diagnostics.
- Update AOM to 3.15.3 and backport pre-scaled layer support to stable libavif.

## 1.3.1 - 2026-11-01

### HarmonyOS SDK preview

- Add an HMOS ARM64/API26 CPU image-encoding SDK cross-build preview for in-memory PNG, JPEGli, WebP, AVIF and JPEG XL encoding.
- Retain C ABI v1, SDR/HDR and gain-map rendition policies, read-only frame borrowing and resource lifetime contracts, with public C headers, CMake files and C99/C++11/C++17 examples.
- Record actual cross-build, target-program and consumer linking, ELF/export/native-runtime audits. On-device loading and execution remain to be validated in a matching target environment.

### Builds and distribution

- Use MSVC Release optimizations and LTO for the Windows application and SDK. Build the Linux application and SDK with WSL Clang 23, and cross-build the HMOS SDK preview with the same toolchain.
- Retain platform optimization, runtime and CPU profiles. Provide formal Windows/Linux applications and SDKs, the HMOS SDK preview, corresponding source and SHA-256 checksums.
- Applications continue to use the signed updater; integrators manage SDK upgrades separately by platform.

## 1.3.0 - 2026-10-31

### Memory pipeline and C ABI SDK

- Add an image-frame processing library with a unified C ABI and shared C headers for C/C++ integration, implemented in C++23.
- Accept caller-submitted CPU pixels, reference-counted FFmpeg software frames, shared-memory slots and Windows D3D11 resources. Retain sources under explicit ownership contracts, including read-only borrowing, negative strides, cropping and explicit color metadata.
- Provide separate native SPSC shared-memory implementations for Windows and Linux. Linux uses anonymous memfd, descriptor passing, process-shared synchronization and pidfd, not ordinary disk files posing as zero-input-copy storage.
- Memory encoding and binary stdin/stdout create no input snapshots or candidate files. Only an explicit final-file sink writes output. Report input copies, conversions and GPU transfers separately; ordinary pipes, GPU readback and encoder internals are not end-to-end zero-copy guarantees.

### SDR/HDR rendition policy

- Retain an HDR base and reverse gain map in JXL/AVIF only for a real SDR/HDR pair. Ordinary single-layer input, zero HDR headroom and HDR/HDR pairs produce the selected single rendition, without inventing an alternate from bit depth, display brightening or provenance flags.
- Keep the HDR JPEG exception: prefer the existing SDR rendition, or automatically roll highlights off to create an SDR base, then preserve HDR with an ISO gain map. SDR-only input still produces ordinary SDR with `--jpeg-hdr hdr`, without inventing HDR.
- WebP and JPEG sdr reuse existing SDR where available and otherwise roll HDR highlights down automatically. PNG retains the selected single HDR/SDR rendition. File and C ABI memory encoding share the policy without changing ABI v1 or read-only pixel borrowing.

### Encoding queue

- Reimport completed images on Windows and Linux without clearing the queue. Preserve completed entries and results that were not reimported; new and reimported entries become pending.
- Deduplicate normalized paths by the last valid import position: `[C,A,C,B]` becomes `[A,C,B]`, not first-occurrence order or a globally sorted batch.
- Separate stable task identity, display position and contiguous run indices. Isolate stale scan/encoding callbacks, prevent starting before accepted imports finish, and retain import locking during encoding/cancellation cleanup. Global presets and existing output-collision policies are unchanged.

### Distribution and compatibility

- Provide separate Windows/Linux dynamic SDK packages with C headers, CMake files, stream tools, examples, AGPL-3.0 and third-party licenses. SDK source has been built with Clang 21.
- Use main as the development branch and retain master for older clients' signed update endpoints. Applications and SDKs are downloaded and upgraded separately.
- Integrate the fixed 1.2.6, retaining paired gain maps, independent still images, resource budgets, DPI and floating-point JXR HDR fixes. Platform conditions and validation scope are documented in the SDK guide and version-specific acceptance records.

## 1.2.6 - 2026-10-30

### Fixes and improvements

- Use the system-suggested destination position for Windows 11 cross-monitor DPI changes while preserving explicit client sizes and legacy-system behavior, avoiding repeated scaling caused by old-monitor position correction. Do not lock the scale factor to mask the issue.
- Backport Slint's Windows update-region repaint fix for stale or blank content after DPI changes and restoration. Preserve partial rendering when Windows has not invalidated a region.
- Persist logical window dimensions, accept valid positive scales below 100%, safely fall back for invalid scales, and clamp before rounding.
- Update libheif to 1.23.7, libaom to 3.15.2, libjpeg-turbo to 3.2.1, LibRaw to 0.22.3, libarchive to 3.8.10, the libplacebo CPU subset to 7.387.0, and Linux curl to 8.23.0, with pinned source, port and patch identities.
- Keep the HDR-main/existing-SDR reverse gain-map policy. AWJ does not control third-party viewer or screenshot rendition selection and tone mapping; do not compensate by darkening HDR or changing required color tags.
- Fix Windows WIC/JXR floating-point RGB decoding. Normalize 16/32-bit float sources into the existing linear FP16 working representation instead of clipping highlights and negative values through UNORM. Float conversion failures no longer silently fall back to SDR; unsupported color contexts fail explicitly.

- Separate the session working-set unlock from input/buffer size protection. Preserve manual budgets and pass the actual unlock state through Windows, Linux and worker processes without saving it in presets.
- Plan memory from source profiles, target dimensions and simultaneously live stages. Distinguish SDR/HDR JPEGli, account for WebP/JXL workspaces, high-entropy PNG output, paired gain-map renditions and resizing. Record budget mode/source, estimate profile and source/target sizes in CSV, including the real budget on preflight failures.
- Preserve both renditions of valid ISO gain-map inputs. Re-encode AVIF/JXL with an HDR main image and an alternate-reconstruction map. Re-encode JPEGli using the existing SDR rendition as its base and a newly generated HDR gain map. WebP/PNG select the existing SDR rendition and tone-map only when no SDR endpoint exists.
- Preserve HDR-base/SDR-alternate direction and explicit headroom instead of unconditionally enhancing or discarding one endpoint. Regenerated pairs do not claim sample-exact losslessness. Unsupported ICC math spaces and corrupt functional gain metadata remain explicit errors.
- Prefer an independent APNG default image over motion. Select independent AVIF stills from parsed primary/sample storage relationships while preserving pure sequences. Reject ambiguous or invalid relationships instead of silently falling back to animation.
- Provide these improvements on Windows and Linux. See the 1.2.6 release notes for targeted validation scope and remaining cross-monitor and third-party HDR display limitations.

## 1.2.5 - 2026-10-24

### UI fixes

- Give the queue-header context menu the same opening animation and option-background transitions as the task context menu.
- Restore initial keyboard focus after the opening clip completes while preserving column toggles, Escape dismissal and mutually exclusive menus.
- Restore the top-left version action: download, verify and install an available update, or open the repository Releases page when no update is available, instead of navigating to the embedded changelog.
- Apply the fixes on Windows and Linux while retaining size comparisons, independent column widths, column visibility and preset persistence. Codec dependency versions and configuration formats are unchanged.

## 1.2.4 - 2026-10-24

### Encoding queue

- Explicitly label source file sizes and add output sizes for direct comparison after successful conversion. Pending, skipped, failed and canceled tasks do not display stale output sizes.
- Resize each column independently by dragging its right divider. Only the column on the left changes width. Maximize, narrow or switch pages without redistributing widths; use the bottom scrollbar to scroll headers and rows together.
- Right-click the header to show or hide the index, file name, folder, source size, output size, status and output or log columns. Restore columns even after hiding all of them. Left-align cell text and ellipsize overflow on the right.
- Use pixel-aligned, single-physical-pixel header dividers that stay thin at high DPI, with softer light/dark colors and unchanged wider drag targets.
- Remove the full-row white focus outline from every column-menu option while preserving checkmarks, mouse interaction, keyboard selection and accessibility states. Fix the task context menu retaining a white background in dark mode.

### Presets and settings

- Start the encoding queue with the built-in defaults. Persist the selected user preset's file identity in AWJ.jsonc and restore it on the next launch.
- Keep the correct selection after catalog reordering, language changes and display-name edits. Fall back to the built-in defaults when the selected file is deleted or invalid, without loading arbitrary paths from configuration.
- Apply the queue and preset changes on Windows and Linux without changing codec dependency versions or the preset-file schema.

## 1.2.3 - 2026-10-20

### Fixes and optimization

- Correct the IPT/PQ operation order when preparing SDR bases from HDR input. Precompute the PQ-domain tone curve and use bounded gamut batches instead of per-pixel perceptual setup, with a safe in-gamut fast path and validation for negative and extended colors and cancellation.
- Derive HDR JPEG display headroom from the actual canonical content peak instead of the theoretical peak of linear input. Keep a serializable positive capacity range for low-luminance content.
- Align JPG auto chroma with AVIF: preserve known source 420/422/444 and use 444 for RGB, RGBA and unknown sources. Grayscale JPG auto uses three-component 444; explicit 400 remains unsupported.
- Omit unsupported chroma choices from the dropdown instead of showing a disabled 400 entry. Normalize unsupported restored values while retaining independent per-format settings.
- Fix saving AVIF 400 presets that could not subsequently be loaded.

### Protocol and packaging

- Support ISO 21496-1 gain maps only. Remove legacy Adobe, Google and Apple gain-map decoding and disable the compute library's XMP decoding fallback, while preserving ordinary XMP, EXIF, ICC and required MPF data.
- Retain the pinned libultrahdr version as the internal ISO compute engine and keep its license. SDR bases retain correct sRGB and 8-bit labels.
- Stage versioned candidates under bin/VERSION without changing the manually managed bin/x64 directory. Separate local candidates from formal release gates, record source and asset fingerprints, and check references and back up user state before version cleanup.
- Fix metadata reads when backing up hidden Windows configuration and update-security state files. Preserve source attributes and timestamps, reuse matching backups idempotently, and keep conflicting content in hash-addressed history without activating old configuration or merging security state.

## 1.2.2 - 2026-10-18

### Fixes

- Fix blurry text caused by resampling at fractional physical coordinates inside rounded Windows UI regions, including scaling factors such as 150% and some 200% layouts. Align the Slint/FemtoVG rounded offscreen layer's texture, clipping path and coverage rectangle to the physical pixel grid together.
- Preserve the original logical clip's physical bounds before alignment so output cannot extend beyond the parent layer's cached area. Keep font families, sizes, weights, corner radii and application DPI awareness unchanged.
- Fix PNG conversion failures for native high-bit-depth AVIF inputs. Normalize PNG storage depth to 8/16-bit and convert 10/12-bit source precision to 16-bit PNG through the existing pixel converter instead of requesting an unsupported PNG depth.
- Fixed native Linux paths throwing on non-UTF-8 filename bytes with libc++, preserving the existing lossless byte fallback.

### Maintenance

- Reapply the idempotent Slint patches during CMake configuration so cached FetchContent sources receive changes to the patch script. Patch contract checks cover initial application, repeat application and rejection of mismatched anchors.
- Add the rounded renderer file to the Windows release cache whitelist. Make `-NoVcpkgInstall` explicitly disable manifest installation during configuration so cache ABI differences cannot reinstall approved dependencies, with regression coverage for both switch states.
- Include copyright notices and complete license texts for optional statically linked C++ runtimes in Clang/Linux builds, and append them to the release NOTICE.
- Add a Linux/libc++ iterator compatibility patch to pinned scnlib 4.0.1, preserving the upstream source archive and existing fast-float patch without upgrading the dependency.
- Include the public standard headers required by native codec modules and let CMake select the Linux update module, fixing standard-module build compatibility with Clang/libc++.
- Add real Winit/FemtoVG pixel regressions comparing direct text, rectangular clips, rounded clips and nested rounded clips. Cover Chinese and Latin text, fractional positions and edge content with and without a parent cache, checking interior coverage and no output outside the original bounds.
- Fix UI tests that repeatedly tried to change one window's constant scale factor. Use a new window for each scale and assert the actual value. Capture the production UI component through a native event loop, wait for a valid GPU frame, and check fonts, dimensions, scaling, light/dark themes and navigation.
- Register native glyph checks requiring a desktop and OpenGL only when explicitly enabled in CTest. Slint remains pinned to 1.18.1, codec dependency versions are unchanged, and the local patch hash is updated.

### Validation scope

- Native Windows glyph checks cover 100%, 125%, 150% and 200%. Production UI component captures with HarmonyOS Sans SC and Microsoft YaHei UI cover light/dark themes and navigation at 150% and 200%, asserting a real Win32 window and NativeOpenGL.
- The original application reproduced the blur without MacType, while patched native glyph tests passed with MacType modules loaded. This fix does not require disabling MacType or changing its configuration or Windows display settings. It does not claim coverage of every MacType configuration.
- Automated checks use per-process Slint content scaling and do not establish coverage of actual system-DPI changes or moving windows between monitors.

## 1.2.1 - 2026-10-12

### Optimization

- Unify target-pixel conversion. Prefer native YUV when decoding AVIF, HEIF, JPG and lossy WebP; reuse compatible layouts and combine matrix, depth, sampling, HDR, crop, rotation, mirroring and resizing into the target pixels. AVIF, JPG and lossy WebP can encode YUV directly; PNG, JXL and lossless WebP convert to RGB as needed.
- Use prepared plane views for Grid cells and remove the old full-image RGBA depth-conversion buffer. Retain luminance analysis for tone mapping, gain-map reconstruction, animation compositing and visual-search reference preparation.
- Add CLI `--cpu-affinity` for logical CPU selection. Auto reserves desktop capacity from the allowed CPUs; explicit `--threads N` uses the full budget, regardless of argument order.
- Move the Windows conversion core entirely into standalone AWJ.com. AWJ.exe contains the GUI, context menus and updater; both GUI conversion paths use COM workers. Preserve legacy EXE forwarding, exit codes and cancellation.
- Encode ordinary large images in the normal queue, removing the pixel-count deferral; keep Grid scheduling separate. Skip unrelated animation/Grid probes for ordinary images.
- Honor process CPU affinity when selecting automatic threads. Disable AOM row-mt for single-thread encoding and retain it for multiple threads.
- Use exactly equivalent bit operations for FP16 reads. Map ordinary HDR output directly into destination pixels with cancellation support, eliminating the extra full-image RGBA16 copy.
- Use JPG as the format name, defaulting to 8-bit YCbCr 4:2:0 with 4:2:2, 4:4:4 and HDR Gain Maps retained. Convert RGB scanlines without a full-image copy and preserve previous format/option aliases.
- Load DX11 and Linux Vulkan metrics on demand and cache device initialization results. Small images and disabled acceleration skip GPU initialization; GPU metric failures switch remaining search candidates to the CPU.
- Reuse CPU reference pyramids, statistics and candidate buffers, reduce GMSD boundary calculations, and move fixed HDR matrices outside pixel loops. Include additional buffers in memory budgets.
- Create WIC factories on demand and reuse them per thread, preserving JXR. Cache GUI OpenGL probes and retain software rendering and ordinary windows when optional graphics features are unavailable.
- Include Gain Map JPEG dimensions and orientation in memory preflight, account for compressed buffers and codec block padding, and use a separate reservation for clearly identified ordinary 8-bit 4:2:0 JPEG. Retain conservative HDR/alpha/unknown estimates and exclusive admission for unknown dimensions.

### Interface

- Reduce the sidebar to 147px, center the AWJ title, and use 16px parameter-page top padding. Keep settings cards at their natural height, with spare space below the content.
- Merge changelog preferences into the default-enabled “Only show changelog after updates”, synchronized with the changelog page. Keep the main switch, version history and manual entry.
- Keep update controls and status on one row; truncate status with an ellipsis and show full text on hover.
- Add repository and QQ links to About. Crop light/dark icons from the original PNG. Caption icons follow the app theme; running taskbar icons follow the Windows system theme.
- Use a 1171px default width and 747px minimum, keep naming buttons and format/preset selectors at their minimum-window widths, and give all six checkboxes the widest localized width before wrapping. Match the canvas, sidebar and native caption, with a slightly deeper light background. Restore separate section cards with 8px corners and matching dark content and controls. Keep the light-blue changelog cards unchanged.

- Keep viewport corners rounded while scrolling, let the native frame cover the right/bottom panel strokes, and separate About descriptions from clickable URLs. Update Windows rendering immediately at the current client size during continuous resizing.

### Maintenance

- Rebuild both READMEs, move development and validation commands to the contribution guide, and remove outdated documents and personal paths.
- Retire legacy update documents and keyring aliases, preserving archive updates, signature verification, replay protection and transaction recovery. Versions 1.0.12 and earlier require a manual upgrade.

## 1.2.0 - 2026-10-07

- Reconstruct supported JPEG, AVIF and HEIC/HEIF gain maps into enhanced pixels in linear light. Ordinary images use the normal conversion path; recognized invalid or unsupported gain maps fail explicitly.
- JPEG automatically preserves HDR: JPEGli encodes the 8-bit SDR base and generated multichannel gain map, with FP16 HDR processing and ISO 21496-1 / MPF packaging. CLI supports `--jpeg-hdr auto|sdr|hdr`; Studio and context menus always use auto. HDR JPEG rejects visual-quality search, and q100 does not imply lossless JPEG.
- Automatically preserve GIF, APNG, WebP and AVIF sequences when converting to AVIF. Composite full canvases before encoding, retain VFR timing, loops and alpha, with automatic tuning and keyframes in Studio, presets and context menus. Animation tune (auto/ssim/psnr) and maximum keyframe interval (0 by default) are CLI-only. Sequences do not force still-image IQ or Grid.
- Match avifenc YUV + auto: retain source 420/422/444; use 400 for grayscale with or without alpha; use 444 for RGB/RGBA and unknown sources. Add forced monochrome AVIF 400 output while retaining alpha. Lossless and 444 do not implicitly select Identity.
- Remove forced top/bottom placement from normal and compatibility Windows context menus; reinstalling clears the old Position value and uses ordinary Explorer ordering.
- Add libultrahdr 2.0.2 and update libaom to 3.15.1, libheif to 1.23.6, libpng to 1.6.59 and Slint to 1.18.1. Lock dependency revisions, source archives and local patch hashes per AWJ version; review the latest stable dependencies when preparing each new version.
- Fix CRC calculation for empty PNG chunks, use fresh extraction timestamps to prevent stale codec objects after dependency updates, and check cancellation between HDR tone-mapping rows.

## 1.1.0 - 2026-09-29

- The built-in preset now shows disabled Install/Remove context menu actions. The context menu preset shares the Common parameters, Resource limits, and Advanced format options structure with the built-in preset; Context menu options form a peer section shown only for applicable presets. The first controls are vertically centered and section spacing is consistent.
- AVIF uses AOM only, so the Encoder row is hidden; the Speed field displays its default value of 5. Toggling the extra `.png` suffix saves the choice and refreshes an already installed context menu without installing one that is absent; failures restore the prior choice.
- Windows context menu and injected user presets retain visual quality, thread, memory, and other parameters, and apply the relevant resource limits to shell commands. User presets persist their menu choices. Linux retains the preset fields without Windows registry integration.

- Studio Parameters now uses one preset selector ordered Built-in default, Context menu, then user presets. The protected Context menu entry has a fixed name and editable description; saving it updates menu settings and synchronizes installed menus. Queue presets remain user presets only.
- The six filename token buttons stay on one row at the minimum window width without growing. Context menu actions sit on the left, preset controls on the right; the preset controls move to the next row when space is tight, followed by Common parameters.
- Muted parameter descriptions show at most four lines and end with an ellipsis when longer. Save actions are blue; delete, context menu removal, and clear queue actions are red.
- After a successful Windows update, a healthy launch and committed transaction now clear all contents of `%LOCALAPPDATA%\AWJimage`; ordinary starts, failures, and rollbacks do not. Hovering the font dropdown no longer moves its scroll position. In wide Settings layouts, the smaller Check for updates button sits beside Show changelog after update.
- Updated to Slint 1.18.0, consolidated version-specific patches, and trimmed unused runtime features while retaining software rendering, FemtoVG, accessibility, and PNG/JPEG/SVG assets.
- Native drag and drop now uses structured file paths. Linux import, queue deduplication, output naming, collision handling, and CLI preserve native path bytes, including spaces, newlines, and non-UTF-8 names. Pickers, directory opening, and font enumeration use argv-based process calls.
- Windows starts conversion by constructing encoder inputs directly, avoiding a full UI queue copy. A 100k-item development sample reduced peak private memory by about 50.6 MiB. Failed atomic configuration writes close the file before removing the temporary file.
- Added a manual update check in Settings and disabled repeated checks while one is active. Removed old v1 UI cache fields while retaining v2 replay protection and keyring state. Preset migration tests cover legacy optional arrays, invalid types, and repeatable saves.
- Newly generated stable v2 archive manifests retain only the current target; prereleases also retain the latest stable declaration and its revocation status. Legacy client endpoints, signature verification, and archive validation remain unchanged.
- Windows Release requires AVX2 and Linux requires x86-64-v3. Release configurations enable IPO/LTO and reject unsupported toolchains instead of silently disabling optimization. Color, HDR, chroma, Grid, and lossless-path semantics remain unchanged.

## 1.0.15 - 2026-09-18

- Fixed the Studio queue crash on **Start conversion**: preparing a run cleared the per-item log with empty braces, which selected `slint::SharedString::operator=(const char*)` and passed a null pointer into `strlen(nullptr)`, so the UI process exited with 0xC0000005 (read at address 0). Clearing now goes through the new `awj::studio::clear_shared_string`, with a regression test. Every release since 1.0.13 is affected, independent of the input format.
- Automatic update checks now run at most 12 hours apart instead of 7 days. Manual checks and channel switches stay unthrottled, and a future timestamp is still treated as untrusted and triggers an immediate check.

## 1.0.14 - 2026-09-17

- Match the active title bar to the navigation background and round queue drop feedback. Rename the JXL option to "Lossless JPG conversion" and remove its adjacent hint. Compatibility menu help now explains automatic elevation without starting AWJ as administrator.
- Start menu settings with installation, removal, and save actions. Rebuild installed menus when switching either direction, including machine-only remnants. Ordinary user menu operations no longer display the elevation overlay. Fix permission validation of machine menu recovery snapshots.

- Includes 1.0.13 cumulatively. Native HEIC/HEIF decoding, percentage scaling, lossless JPEG-to-JXL conversion, and updater endpoint fixes retain their separate entry below.
- Added a default-off Windows setting above WIC fallback: Compatibility context menu (requires administrator privileges). Without an installed menu, the preference applies on the next installation. Existing menus migrate immediately. Default mode retains the per-user shared tree; compatibility mode uses static SubCommands and the 64-bit machine CommandStore while presets remain owned by the original user.
- Elevation runs only for explicit menu operations. The helper verifies its IPC peer and handles fixed machine entries only, without trusting user-writable machine recovery snapshots. Administrator-protected machine snapshots and separate user journals use durable commit records to coordinate configuration recovery. Failure or cancellation retains the original menu and setting; repeated actions are blocked during the operation.
- Unified translucent blue drop feedback. Queue details open on normal release and remain closed after drag reordering. Fixed Linux event binding, source-row mapping under failure filtering, and moving column-resizer coordinates while keeping headers aligned with rows.
- Queue deduplication uses a set and reuses scan results, with exception-safe insertion into the list and set. Linux path keys preserve case. Ordinary work uses a typical estimate for concurrency planning and cumulative memory admission to fill available capacity; oversized inputs are rejected before decoding and identical output paths remain serial.
- Closing during conversion requires confirmation. Windows keeps the window open if forced termination fails; Linux requests cancellation and waits for cleanup. Split Windows Studio configuration, queue, import, menus, updates, and execution into focused modules.

## 1.0.13 - 2026-09-16

- Added proportional 1–100% scaling to Manual Size. The percentage shares one target-size calculation with maximum width, height, long edge, and short edge; Studio, shell-menu parameters, user presets, and `--scale-percent` all use the same value. Any actual resize disables AVIF lossless passthrough and JPEG-to-JXL bitstream transcode so size limits cannot be bypassed.
- Added native HEIC/HEIF decoding with pinned libheif 1.23.4 + libde265 1.1.2, built with the HEVC decoder backend only and no encoders or dynamic plugins. Decoding preserves source 4:2:0/4:2:2/4:4:4 identity, bit depth, NCLX/CICP, full/limited range, HDR/ICC, alpha, and container transforms; WIC remains the Windows fallback for other formats.
- Added a default-on “Lossless for JPG conversion” JXL option. Eligible JPEG inputs use libjxl JPEG bitstream transcode; unsupported inputs or failed transcodes fall back to the existing pixel encoder and quality mapping. The setting is shared by Studio, shell-menu parameters, presets, and CLI.
- Refined Studio layout: the six queue checkboxes use the smallest equal width required by the active language with fixed spacing, so wider windows no longer stretch the gaps. Parameters now expose Delete Preset next to Save Preset, disabled for the built-in default and while a task is running.
- Kept Windows classic shell integration HKCU-only and elevation-free while completing extension, directory, preset, and parameter synchronization on the existing shared-tree transaction model. Legacy HKLM entries are detected and reported only; machine-level modification is explicitly refused. Preset atomic writes now retry bounded transient Windows sharing conflicts without changing journal/recovery semantics.
- Unified product versioning on the root `VERSION` file and added `--version`. The updater now prefers unversioned `update-keyring.json` / `update-archive.json` endpoints and falls back to legacy names only when the new pair is missing; signature, corruption, or replay failures never trigger downgrade fallback.
- Windows queue status, timing, and log events now update individual rows, with indexed task lookup and incremental counters. Failed tasks use a filtered model while preserving source indices for selection, details, and drag operations. Logs share storage, clearing the queue releases its old model, and fonts and update history load on demand.
- Fixed brightness errors when storing decoded 10/12-bit HEIC samples in the 16-bit pixel pipeline, PNG output for HEIC images without alpha, and duplicate EXIF rotation after container transforms. Tile scheduling no longer multiplies the codec thread budget, and pixel copying responds to cancellation.

## 1.0.12 - 2026-09-11

- Fixed a reentrant Slint focus borrow by releasing it before callbacks. Added a window activation/focus regression that reproduces the panic without the patch.
- Split Studio into queue, common parameters, menu parameters, settings, and preset editor components with shared capabilities and controls. Progressive JPGLI forces Huffman optimization. Shell conversions use regular quality and automatic resource budgets without rewriting preset values.
- Fixed queue detail overlap, click-through, and scroll restoration; aligned the six options, template buttons, and selectors at a minimum width of 820. Applied neutral dark colors and left-anchored shell progress. Drop feedback follows the actual input/output/queue target, with DPI-aware Windows coordinates, single-item output drops, and COPY behavior.
- Upgraded Shell registration to v4: per-extension and directory HKCU entries, two fixed shared-tree slots, exact schema verification, parent references switched last, and rollback. Removed the generic image entry. Normal operations need no elevation; legacy HKLM cleanup is a separate user-triggered fixed-whitelist operation.
- Enforced unique preset names and file collision checks, confirmed deletion, recoverable rename/delete, and up to 10 injected preset submenus with five formats each. Installed menus reconcile parameter, preset, and executable-path changes.
- Removed SVT, Zen, and their Rust bridge; AVIF now uses libavif/AOM with automatic AOM Grid. CLI auto/aom remains compatible; removed encoders/options fail explicitly. Fixed automatic wide-image downscaling and Grid decoder dimension limits while preserving dimensions, chroma, HDR CICP, and alpha.
- Reassigned per-image threads after effective concurrency is known. Tightened AVIF/PNG memory estimates using large, mixed, Grid, and 8/16-bit noise measurements; insufficient budgets reject before decoding.
- Added row-wise PNG RGB precision quantization: q100 bypasses quantization; q1–99 retain 8/16-bit storage, at least 10 significant bits for 16-bit RGB, and original alpha precision. Independent per-channel sBIT covers round trips, endpoints, transforms, and cancellation. See docs/png-quality-1.0.12.md for the frozen mapping and measurements. PNG does not use visual-quality search.

## 1.0.11 - 2026-09-05

- Prerelease: Windows Explorer external file/folder drops now use native OLE `IDropTarget` + `CF_HDROP`. File selection, folder selection, Explorer drops, and command-line inputs converge on one C++ import pipeline, while Slint components/theme and the C++ import/path-picker/platform bridges are split by responsibility without changing queue deduplication, ordering, collision, or encoding semantics.
- Studio visual-quality guidance now says `Recommended: leave blank`. Blank input continues to use the regular quality parameter directly; when visual-quality search is explicitly needed, starting around 50 is recommended, with clear notice that repeated GMSD / MS-SSIM search encodes are significantly more expensive. The 1–100 range, blank default, search algorithm, and encoding behavior are unchanged.
- Normalized the Windows classic shell context menu to an HKCU-only, no-elevation static cascade with one vendor-qualified command/order source, perceived-type fallbacks, legacy/optional-command cleanup, transactional rollback, and strict drift validation. The final cascade uses the `ExtendedSubCommandsKey` REG_SZ shared-tree pointer layout empirically verified on the current Windows Shell, with the compatibility/documentation gap versus current Microsoft Learn explicitly retained.
- Embedded CHANGELOG generation now uses UTF-8-safe chunked literals to avoid MSVC C2026 oversized-string failures, with byte-exact reconstruction tests for both languages and synthetic multibyte UTF-8 boundary coverage.
- Fixed the Windows 1.0.9→1.0.10 updater rollback caused by health readiness depending on mutable `pending_update_version` cache state. Readiness is now bound to the helper-verified target version matching the running build version, while signed keyring/manifest checks, asset/member hashes, transaction/session validation, the 30-second event wait, 3-second stay-alive gate, and rollback remain intact. 1.0.11 remains a prerelease and preserves the existing updater compatibility floor so deployed 1.0.9/1.0.10 clients can directly select it.
- Release validation for this version continues to respect the safety boundary: F6, screenshot/screen-capture, capture, and raw-WGC functional tests were not executed. Directory Opus is outside this work item's acceptance scope.

## 1.0.10 - 2026-09-01

- Prerelease: reworked Studio tooltip and output-format interactions so tooltip lifetime no longer repeatedly drives repainting. Queue output order is now AVIF, AVIF.png, WebP, JXL, JPGLI, PNG, with an explicit UI-to-backend format mapping that preserves existing backend format indices. PNG is editable in parameter settings while retaining fixed lossless semantics; queue action buttons remain equal-width in one- or two-row layouts, and the visual-quality UI now documents 50 as the recommended value.
- Backported the Slint/Winit AccessKit component-lifetime guard. If a window component has already been destroyed, an accessibility-tree rebuild now returns an empty TreeUpdate instead of unwrapping a missing component, fixing the identified Windows FAST_FAIL_FATAL_APP_EXIT crash path. Per the task safety constraint, F6 and all screenshot/capture-function tests were not executed for this release.
- Fixed the applied-bit-depth regression for FP16/scRGB 16-bit sources encoded to AVIF through AOM, keeping that path at the intended 12-bit depth and adding regression coverage.

## 1.0.9 - 2026-08-30

- Prerelease: fixed the 7z updater rejecting legitimate directory entries. The extractor now skips only safe directories that are necessarily implied by signed manifest member paths, while continuing to reject extra directories, traversal, links, special entries, duplicates, and unsigned files. Regression coverage includes accepted and rejected real directory entries, restoring compatibility with older archives including 1.0.8.
- The Windows release archive is now a strict flat four-file package: `AWJ.exe`, `AWJ.com`, `LICENSE`, and `NOTICE.txt`. In-archive `.sha256` files, `BUILD_INFO.txt`, `THIRD_PARTY_NOTICES.txt`, and `THIRD_PARTY_LICENSES/` are removed; the signed v2 manifest continues to bind archive/member size and SHA-256.
- `NOTICE.txt` consolidates build information, third-party notices, and required full third-party license texts. The Linux archive is likewise flattened to exactly `AWJ`, `LICENSE`, and `NOTICE.txt`, with exact-member validation in the packagers.

## 1.0.8 - 2026-08-30

- Prerelease: AVIF now has explicit color-representation modes. The default `yuv` always uses a non-Identity matrix; `source` follows the source YUV/RGB Identity representation; `rgb` forces RGB(A)/GBR(A) Identity + 4:4:4 and selects AOM when the encoder is automatic. CLI, presets, Studio, and encoding diagnostics use the same contract.
- AVIF can optionally append `.png` to produce a complete `.avif.png` filename while the payload remains AVIF. Collision numbering, same-directory `-converted` naming, and Studio worker manifests treat the double extension as one unit.
- Fixed lossless AVIF color semantics and bitstream-passthrough eligibility: eligible YUV 420/422/444 AVIF files can preserve the original bitstream; YUV no longer switches implicitly to Identity at q100/4:4:4, invalid or unknown matrices on BT.2020 sources fall back to BT.2020 NCL, and other sources fall back to BT.709.
- Studio Parameters adds AVIF color-representation and `.avif.png` compatibility controls; presets persist the new field, queue drag/drop and multi-target scans use deterministic ordering, and queue context actions, failed-only filtering, and prerelease changelog markers are tightened.

## 1.0.7 - 2026-08-24

- Prerelease: Functionally identical to 1.0.6 and provided only for the 1.0.6→1.0.7 archive auto-update test; normal users should continue to download 1.0.6.

## 1.0.6 - 2026-08-24

- Prerelease: the updater now has a two-root-authorized release keyring, key IDs, signed `issued_at` / `expires_at`, revocation, and a maximum 180-day lifetime. v1, v2, and keyring sequence plus raw SHA-256 persist through an inter-process lock and atomic state file; rollback, changed bytes at one sequence, and damaged state fail closed, while the helper re-verifies the keyring and v2 manifest.
- Preset loading now accepts legacy `[null]` / `[integer]` `visual_quality` values and rewrites them as proper scalars on the next save, so `测试.jsonc` can again appear in Parameters and Queue. CLI adds `--list-presets` to dynamically show executable-adjacent valid presets and invalid-file diagnostics.
- Windows CLI adds `--stdin-wgc-rgba16f <width>x<height>` for one exact-length piped `DXGI_FORMAT_R16G16B16A16_FLOAT` linear-scRGB frame; it uses a secure temporary file through the existing HDR path and rejects short/long data, missing dimensions, and unknown bare RAW.
- Added a Windows 11-style rounded application icon; the three file-time choices follow “Write runtime log” and wrap on narrow windows. The changelog scrolls downward normally again, and the three automatic-update choices in Settings are horizontal.
- Fixed the sidebar “New version available” hover card: it is now opaque and clipped as a compact prompt, while the full release notes remain on the Changelog page so long summaries cannot bleed through the card or cover navigation.
- The release tooling now fixes LF raw bytes for signed keyring/v2 manifests and handles an existing one-entry manifest safely. `AWJ_Linux.7z` is packaged natively on Linux and verifies its executable bit; Windows only verifies its content and hashes.

## 1.0.5 - 2026-08-24

- Prerelease: Functionally identical to 1.0.4. This build only supplies the raw `AWJ.exe` / `AWJ.com` needed for the Windows 1.0.3→1.0.5 updater bridge test; normal users should download the 1.0.4 archive assets.

## 1.0.4 - 2026-08-21

- Prerelease: fixed changelog cards whose fixed body height clipped and overlapped text; the page now embeds the complete history from the earliest release, retaining the Chinese original for legacy entries without an English translation. The sidebar title remains centered while the version marker and rule move 16 px left.
- The encoding queue now independently selects AVIF, WebP, JXL, JPGLI, or PNG plus an optional user preset, and snapshots that choice for the whole batch at start. Ordinary queues default to AVIF, keep metadata, and do not preserve Windows creation/modification/access times. The Parameters format switch only edits one of five parameter groups; built-in defaults are not written to root config.
- Input and output paths accept one complete pair of surrounding double quotes. Native Slint drops accept files and directories regardless of the file/folder selector; output rejects multiple targets. Right-clicking a queue item no longer changes the detail selection.
- Added executable-adjacent `preset/*.jsonc` user presets with five complete format parameter sets, Unicode-safe names, strict schema validation, default fallback for missing fields, and a full-window name/description save overlay.
- `AWJ.jsonc` now white-lists settings, context-menu parameters, and update-security state; ordinary queues, paths, window state, and ordinary parameters are not persisted. Visual-quality fallback output defaults on; AVIF's default speed is 5 and an empty speed restores that value.
- Windows CLI now exposes creation/modification/access timestamp preservation. Times are captured before input read and written only after the output commits; a write failure warns without discarding a valid image. Linux CLI neither lists nor accepts those options.
- HDR-to-SDR now uses libplacebo's CPU-only spline tone mapping and perceptual gamut mapping. PQ, HLG, and FP16 scRGB follow explicit HDR semantics and target 100-nit BT.709/sRGB SDR while retaining non-color metadata.
- The updater now uses a signed v2 archive manifest: Windows/Linux download `AWJ_Win.7z` / `AWJ_Linux.7z`, verify every required member's size and SHA-256, and reject traversal, links, extra members, and archive bombs. Windows and writable Linux installs atomically replace, health-check, and roll back.
- Updated Slint, the vcpkg baseline, and release locks; added the CPU-only libplacebo overlay, libarchive 7z extraction, and their third-party notices.

## 1.0.3 - 2026-08-19

- Prerelease: fixed the lifetime of the current user's Windows proxy configuration during update requests, keeping manual proxy and PAC/auto-detected results valid for the whole request and safely falling back to direct routing when discovery is unavailable.
- Prerelease: fixed update-channel focus after switching, keeping one blue focus ring the same width as the combo box instead of leaving a black border behind.

## 1.0.2 - 2026-08-10

- Prerelease: when automatic proxy discovery (WPAD/PAC) is unavailable, fall back to WinHTTP's default route instead of rejecting a direct connection; an explicitly configured manual proxy still takes precedence.
- Prerelease: Windows update requests now honor the current user's manual proxy, PAC, and auto-detect settings; when the user profile is unavailable, WinHTTP's default proxy remains in effect and proxy addresses are never logged.
- Prerelease: the update-channel combo keeps focus while automatic checking disables interaction, so focus no longer jumps to the “Show changelog” checkbox or paints a black focus border.
- Prerelease: fixed Windows updates when LocalAppData staging and the installed application are on different volumes; the helper now copies to a same-volume temporary and atomically replaces the target while preserving rollback.
- Prerelease: fixed release-script parsing when continuing an existing manifest so sequence/version validation does not treat the field label as a version component.
- Prerelease: isolated all test executables under `bin/x64/tests/<configuration>` so cross-platform builds and release cleanup cannot overwrite test artifacts.
- Prerelease: changed the changelog page to show the complete version-sorted release history from the signed manifest; removed manual checking so update checks remain automatic.
- Prerelease: embedded the bilingual major-version history in the changelog page and merged it with verified manifest entries; removed explanatory and empty-state text.
- Prerelease: atomically persist the latest verified manifest bytes and signature with the existing config, then re-verify them at startup so the complete history remains available offline between automatic checks.

## 1.0.1 - 2026-08-09

- Added the signed update foundation. The client accepts only a static `update-manifest.json` whose original deterministic UTF-8 bytes verify against the embedded Ed25519 public key. A monotonic sequence rejects replay, versions use strict integer MAJOR.MINOR.PATCH comparison, and stable/prerelease filtering is explicit.
- Added a clickable version label, persistent update dot, and a first-class changelog page beside Queue, Parameters, and Settings. Settings now expose the update channel, changelog visibility, automatic-check status, and the last successful check time. Hovering, opening the page, navigating, restarting, or a failed check never clears the dot.
- Windows checks and downloads run on a cancellable worker with WinHTTP timeouts, response limits, and an exact host allowlist. Installation re-fetches and re-verifies the manifest, then verifies each asset's declared size and SHA-256. Updates are blocked while encoding; unwritable installs open the Release page without requesting elevation.
- The Windows helper derives the install directory from its parent process handle and can replace only sibling `AWJ.exe` and `AWJ.com`. It backs up both files, journals the transaction, replaces the pair, launches the new build, and waits for a health signal. Missing health, early exit, or any replacement failure restores the full old pair; the next launch can also recover an interrupted transaction.
- Unified update-state and normal Studio config commits on the UI thread. Windows config writes now use a same-directory temporary file, `FlushFileBuffers`, and atomic replacement. Integer config storage is 64-bit, avoiding the Unix timestamp overflow in 2038.
- Corrected AVIF q100/visual-quality 100, CICP, and clamped-grid help and documentation to match source-aware automatic chroma, HDR metadata precedence, and smaller edge cells. Benchmark result paths, titles, and profiles now derive their version from `VERSION`.
- Corrected public Windows/Linux build and packaging instructions. Archives include `LICENSE`, `THIRD_PARTY_NOTICES.txt`, and `BUILD_INFO.txt` and are followed by an archive-list check. Portable Linux presets are separated from maintainer-only compiler-wrapper presets.
- Corrected the pinned `zenravif 0.1.3` AGPL-3.0-only/commercial dual-license notice and documented the updater's libsodium and nlohmann JSON dependencies. The release script now requires bilingual changelog entries, a deterministic manifest, an explicit sequence, a signing seed, and a matching embedded public key.

## 1.0.0 - 2026-07-30

- Added instant Chinese/English Studio switching with translations bundled into the executable and persisted on Windows.
- Reworked parameter-help layout and narrow-window wrapping, fixed C++ module dependency declarations, and hardened GUI crash diagnostics and worker exception boundaries.
- Updated the dependency baseline and pinned codec/UI sources, fixed the upstream `svt-av1-hdr` chroma scaling assignment during configure, and aligned benchmark assumptions with source-aware AVIF chroma.
- Corrected automatic memory budgeting, removed the obsolete context-menu preset selector, and expanded regression coverage for defaults and UI behavior.
