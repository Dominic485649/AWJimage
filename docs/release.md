# 构建发布包

[项目首页](../README.md) · [构建环境](../CONTRIBUTING.md) · [更新安全](update-security.md) · [English](release.en.md)

## 候选与正式发布

先用带优化的 Windows x64 版本检查实际使用体验，再核对本版中英文发布说明和下载列表。这两项都要由发布负责人明确确认。Linux 与 SDK 的构建验证可提前进行。候选包只供本地审查，正式发布需要同一份干净的源码、匹配版本的标签和完整的验证结果。

更新版本时同步检查 `VERSION`、应用和 SDK 的 `vcpkg.json`、`cmake/codec-dependencies.json`，并在两份更新日志顶部写入同版本、同日期的条目。应用内更新日志和签名清单会读取这些条目。

## 版本目录约定

- 新版本只投放到 `bin/<VERSION>/`，按 `Windows/`、`Linux/` 放置扁平平台包，并附 `AWJ_Win.7z`、`AWJ_Linux.7z` 和 `SHA256SUMS`。
- `bin/x64/` 由用户手动管理。发行、验证和清理工具都必须拒绝把它作为写入、移动或删除目标。
- 构建／测试中间产物在项目 `build/` 的独立工作目录，通过 `AWJ_RUNTIME_OUTPUT_ROOT` 显式隔离。已有有效编译缓存和依赖可以复用，不要求每次冷构建。
- 平台归档只收固定成员。Windows 为 `AWJ.exe`、`AWJ.com`、`LICENSE`、`NOTICE.txt`；Linux 为 `AWJ`、`LICENSE`、`NOTICE.txt`。本地验证、用户数据备份和签名工具不进入归档。

## 本地候选

1. Windows 使用 `release.ps1 -LocalCandidate -SkipUpdateManifest`，可指定本项目内的独立 build、runtime、vcpkg installed 和源缓存路径。脚本记录源码指纹，并在编译前后核对源码未变化。
   1.4.0 起，Windows 的 Skia 依赖也使用静态 MSVC CRT。从源码构建 Skia 时使用 LLVM 和 Windows SDK。如果 Windows 路径长度限制影响构建，可用上游支持的 SKIA_SOURCE_DIR 指向已同步依赖的短路径。AWJ 主程序仍由 MSVC 构建。
2. Linux 必须在原生文件系统编译和打包。现有 WSL 工作区可就地增量修复，稳定后统一源码差异；不通过 Windows 共享路径或 `/mnt` 编译。
3. Linux 打包器使用 `--local-candidate --build-directory <原生构建目录>`，保持原有 Clang 23／libc++／Release／IPO／x86-64-v3，再做一次增量构建并绑定二进制 SHA256 与前后源码指纹。记录真实 HEAD 与 dirty 状态；旧 `--candidate-head` 仍要求干净源码，不将其误用作 dirty 工作区许可。
4. Windows 审查候选可以先单独交付，不要求为用户审查提前构建 Linux。组装完整跨平台候选时，两平台必须具有相同源码指纹、正确版本和有效 patch 锁；完成对应的两平台测试、HDR 数学、ISO 协议、采样、原生 UI 和原始 JXR 验收后，使用 `scripts/package-release.ps1 -LocalCandidate -VerificationReportPath <验收报告>` 验证报告及两平台构建证据，再创建全新 staging。
5. 校验版本、许可、成员白名单、归档往返 SHA256、Linux 可执行位和运行自检，通过后投放 `bin/<VERSION>/`。拒绝先删除输入或覆盖未知的已存在版本目录。
6. 对投放后的真实产物完成自动化验收，保存 `verification/acceptance.json`。未通过时保留旧版本，不把构建或压缩退出成功当作全部验收。

本地候选不推送、不自动打 tag、不公开发布，不签或改写正式更新清单。源码指纹算法为 `sha256/git-normalized-source-v1`，只覆盖源码白名单，不读取或哈希私钥、运行配置、bin/build 或本地素材。

## 旧版本与无效缓存

每次新版本验收后，先生成项目限定的清理清单，再备份旧版本用户配置、预设和防回放状态，逐文件校验。备份按来源版本分开，不自动激活或合并旧安全状态，不降低 sequence／revocation floor。

只将可确认属于本项目、可重建、无当前引用的缓存列为候选。根目录、`bin/x64/`、仓库外路径、链接越界、活跃进程引用、dirty 工作副本、有效工具链／依赖、原始 artwork、样本及未知素材均受保护。文件夹名字含旧版本不等于缓存失效。

删除动作与清单／备份分离。实际清理必须同时通过路径和归属重检，并获得执行环境允许。权限拦截时只生成清单与备份，报告未删除项目，不能绕过或声称清理成功。

## 正式发布

正式 Windows／Linux 从同一干净源码提交构建，保留 AVX2／x86-64-v3、IPO/LTO、既定运行库和完整许可证。Linux 正式包要求匹配版本 tag；本地候选不能通过 `SkipManifests` 混入正式入口。

正式 `scripts/package-release.ps1` 仍需渠道、递增 manifest sequence、受信密钥环、发布委派 key ID、公钥、仓库外 seed 与到期时间。最终源码稳定并完成相应验证后，先按用户授权创建精确本地版本 tag，供 SDK 与对应源码门禁绑定；tag 不因后续元数据提交而移动。验证签名及本地归档后，才由另行明确授权的发布步骤推送 tag／创建 GitHub Release；上传后以本地最终产物哈希与已认证的平台附件清单、大小、状态及可用摘要核对，不下载已上传附件或匿名流式读取附件作验证，未执行的下载或匿名可访问性检查保持未执行。最后提交与实际资产匹配的更新清单及签名。

Windows 应用与 SDK 均使用真正的 MSVC `cl.exe`，不以 clang-cl 或 MSVC ABI 兼容替代。应用入口 `release.ps1 -Generator Ninja -BuildTests -SkipUpdateManifest` 自动定位 MSVC；默认 VS 2026 生成器同样保留。SDK 使用 `scripts/build-sdk.ps1`。两者启用完整 Release 优化、`/GL` 和最终 `/LTCG`；应用保持 AVX2，SDK 保留 x64 部署基线。更换编译器须隔离旧 Clang 的 BMI/对象/构建树；只复用身份和编译条件匹配的源码及依赖。正式入口继续要求干净 tag、静态运行库与实际 MSVC/优化证据。

### SDK 与对应源码（1.3.0 起）

- 1.3.1 起使用严格独立 profile：Windows SDK 为 `windows-x64-msvc`，Linux 为 `linux-x64-clang23`，HMOS 为 `hmos-arm64-api26-clang23`。各平台在原生 host 运行 `scripts/package-sdk-release.cmake`，显式提供 `TARGET_PROFILE`，并传入 `WORK_ROOT`、`INSTALL_DIRECTORY`、全新的 `OUTPUT_DIRECTORY` 和实际 `BUILD_EVIDENCE`；Windows/Linux 另传真实 CTest `TEST_REPORT`，1.3.5 起的 HMOS 按下述跨构建契约传递实际构建与链接输入。Windows 的 `MSVC_DIRECTORY` 指定可信 cl.exe/link.exe 目录；`LLVM_DIRECTORY` 在 Windows 只提供 LLVM23 二进制检查工具，在 Linux/HMOS 同时提供 Clang23 编译器。当前入口不再接收旧 Clang21 profile 或逐版本 HMOS 预览；复现历史发行请使用对应版本 tag。
- 构建记录必须绑定同一干净 tag 的提交、源码指纹、真实编译器与有效配置、完整 native codecs、实际库及对应报告摘要。Windows/Linux 在归档回解位置核对 C 导出，构建并运行安装后的 C++20 示例和迁移后的 `awj-stream`，JUnit 出现失败、跳过或缺项时拒绝发布。HMOS 按明确的跨构建验收层核对链接，不以桌面运行记录替代。
- `scripts/package-source-release.ps1 -OutputDirectory <本项目build下的新目录>` 从正式提交生成对应源码归档，并校验版本及 SDK、构建脚本和许可成员。
- 将 SDK 与源码的 `asset-evidence.json` 一起传入正式应用打包器的 `-AdditionalAssetEvidencePaths`。1.3.0 固定双平台 SDK 与源码三个角色；1.3.1 起固定 Windows/Linux/HMOS 三份 SDK 与源码四个角色，未知、重复、缺失及大小写变体均拒绝。统一生成七项资产、SHA256SUMS 与 acceptance.json，应用更新包的成员白名单不变。

- 版本目录已有候选且路径被其他任务引用时，可显式传 `-PreserveVersionCandidates`：只向版本根投放全新正式成员，任何同名目标均拒绝，保留既有候选原路径；不删除、迁移或覆盖候选。

#### HMOS 长期跨构建发行（1.3.5 起）

HMOS 使用 `hmos-arm64-api26-clang23` 交叉构建，状态为 `cross-build`。Windows 和 Linux 保留 `target-verified`，需要实际执行验证。

- 保留干净精确 tag、真实 Clang23/Native26、有效 Release/IPO 配置、原静态运行库、完整五编码器、七个实际目标可执行程序和一个归档回解 C++20 示例的交叉链接、精确 C 导出、完整许可、成员白名单及归档往返摘要。
- 新 HMOS 角色保持 `sdk:hmos-arm64-api26`，回执使用 `mode=formal`、`status=cross-linked`、`validation_tier=cross-build`；目标执行和 loader 均明确为 `not-run`。`passed` 的构建/链接/归档检查不表示设备运行通过。
- 真实构建入口产生 `hmos-build.json`，链接归档回解的 C++20 示例后产生 `hmos-cross-link-consumers.json`。SDK-BUILD 与外部回执绑定两份普通附件、同一源码/库及其摘要；最终归档再次回解验证，不重写旧报告迁就输出。
- 包内 `VALIDATION.txt` 中英说明验收范围。该路径不要求或接收伪装成目标运行通过的 JUnit、runner 或 loader 报告；不得用 host 结果冒充 HMOS。源、目标配置、Native/resource 输入和编译/链接过程仍须真实、可追溯。
- 资产文件名、三个 SDK 与对应源码四角色、公开七项资产，以及签名、有效期、sequence、防回放和上传后非下载核验规则保持不变。

### main 与旧版更新入口

开发主线为 `main`，历史版本通过 tag 保留。已取消 `master` 兼容入口，不再维护双分支同步；后续更新元数据沿当前主线与既有签名发布流程管理。

签名和轮换见 [更新安全](update-security.md)。候选不得写入正式清单，不静默轮换信任根；1.0.12 及更早版本需手动升级。
