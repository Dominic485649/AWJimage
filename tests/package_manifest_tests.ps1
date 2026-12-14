$ErrorActionPreference = 'Stop'
# Load only pure selection functions; never run packaging or access signing keys.
$Path = Join-Path $PSScriptRoot '../scripts/package-release.ps1'
$Tokens = $null
$Errors = $null
$Ast = [Management.Automation.Language.Parser]::ParseFile($Path, [ref]$Tokens, [ref]$Errors)
if ($Errors.Count) { throw "Packaging script has parse errors: $Errors" }
foreach ($Name in @('Get-SortedEntries', 'Get-CurrentArchiveEntries')) {
    $Node = $Ast.Find({ param($Node) $Node -is [Management.Automation.Language.FunctionDefinitionAst] -and $Node.Name -eq $Name }, $true)
    if (-not $Node) { throw "Missing function: $Name" }
    . ([scriptblock]::Create($Node.Extent.Text))
}
$History = @(
    @{version='1.0.9'; channel='stable'; revoked=$false},
    @{version='1.0.15'; channel='prerelease'; revoked=$false},
    @{version='1.0.10'; channel='stable'; revoked=$true})
$New = @{version='1.1.0'; channel='stable'; revoked=$false; assets=@{hash='unchanged'}}
$Selected = [object[]]@(Get-CurrentArchiveEntries $History $New)
if ($Selected.Count -ne 1 -or -not [object]::ReferenceEquals($Selected[0], $New)) {
    throw 'Stable release retained history or changed the target'
}
$RoundTrip = @{schema=2; sequence=42; entries=$Selected} | ConvertTo-Json -Depth 8 | ConvertFrom-Json
if ($RoundTrip.entries -isnot [array] -or $RoundTrip.entries.Count -ne 1) {
    throw 'Singleton entries lost JSON array shape'
}
$New.channel = 'prerelease'
$Selected = @(Get-CurrentArchiveEntries $History $New)
if ($Selected.Count -ne 2 -or $Selected[0].version -ne '1.0.10' -or -not $Selected[0].revoked) {
    throw 'Prerelease lost stable declaration or resurrected revoked target'
}
if (@(Get-CurrentArchiveEntries @() $New).Count -ne 1) { throw 'First release selection failed' }
$Rejected = $false
try { Get-CurrentArchiveEntries $History $History[0] | Out-Null } catch { $Rejected = $true }
if (-not $Rejected) { throw 'Duplicate version accepted' }

# 只求值参数拼装语句，不执行发行脚本、安装依赖或访问签名密钥。
$BuilderPath = Join-Path $PSScriptRoot '../release.ps1'
$BuilderTokens = $null
$BuilderErrors = $null
$BuilderAst = [Management.Automation.Language.Parser]::ParseFile($BuilderPath, [ref]$BuilderTokens, [ref]$BuilderErrors)
if ($BuilderErrors.Count) { throw "Windows builder has parse errors: $BuilderErrors" }
$InstallFlagNodes = @($BuilderAst.FindAll({
    param($Node)
    $Node -is [Management.Automation.Language.AssignmentStatementAst] -and
        $Node.Left -is [Management.Automation.Language.VariableExpressionAst] -and
        $Node.Left.VariablePath.UserPath -eq 'ConfigureArgs' -and
        $Node.Right.Extent.Text.Contains('-DVCPKG_MANIFEST_INSTALL=')
}, $true))
if ($InstallFlagNodes.Count -ne 1) { throw 'Windows builder must explicitly set the vcpkg manifest-install option once' }
function Test-BuilderInstallSwitch([bool]$SkipInstall) {
    $NoVcpkgInstall = $SkipInstall
    $ConfigureArgs = @()
    . ([scriptblock]::Create($InstallFlagNodes[0].Extent.Text))
    $InstallFlags = @($ConfigureArgs | Where-Object { $_.StartsWith('-DVCPKG_MANIFEST_INSTALL=') })
    $Expected = if ($SkipInstall) { '-DVCPKG_MANIFEST_INSTALL=OFF' } else { '-DVCPKG_MANIFEST_INSTALL=ON' }
    if ($InstallFlags.Count -ne 1 -or $InstallFlags[0] -cne $Expected) {
        throw "Windows builder ignored NoVcpkgInstall=$SkipInstall"
    }
}
Test-BuilderInstallSwitch $true
Test-BuilderInstallSwitch $false
$TestFlagNodes = @($BuilderAst.FindAll({
    param($Node)
    $Node -is [Management.Automation.Language.AssignmentStatementAst] -and
        $Node.Left -is [Management.Automation.Language.VariableExpressionAst] -and
        $Node.Left.VariablePath.UserPath -eq 'ConfigureArgs' -and
        $Node.Right.Extent.Text.Contains('-DBUILD_TESTING=')
}, $true))
if ($TestFlagNodes.Count -ne 1) { throw 'Windows 构建须显式拼装唯一测试开关。' }
foreach ($Enabled in @($false,$true)) {
    $BuildTests=$Enabled; $ConfigureArgs=@()
    . ([scriptblock]::Create($TestFlagNodes[0].Extent.Text))
    $Expected=if ($Enabled) { '-DBUILD_TESTING=ON' } else { '-DBUILD_TESTING=OFF' }
    if ($ConfigureArgs.Count -ne 1 -or $ConfigureArgs[0] -cne $Expected) { throw '正式构建测试开关失效。' }
}
$GeneratorNodes = @($BuilderAst.FindAll({
    param($Node)
    $Node -is [Management.Automation.Language.IfStatementAst] -and
        $Node.Clauses[0].Item1.Extent.Text -ceq '$Generator -eq ''Ninja'''
}, $true))
if ($GeneratorNodes.Count -ne 1) { throw 'Windows 构建缺少唯一的 Ninja/VS 参数边界。' }
# 自动发现和手动选择都会先得到已验证的 MSVC 工具链。
$Msvc = @{
    compiler='C:/Visual Studio/bin/cl.exe'; linker='C:/Visual Studio/bin/link.exe'
    archive='C:/Visual Studio/bin/lib.exe'; resource='C:/Windows Kits/bin/rc.exe'
}
$Generator='Ninja'; $CompilerDirectory=''; $ConfigureArgs=@()
. ([scriptblock]::Create($GeneratorNodes[0].Extent.Text))
$ExpectedTools = @{
    C_COMPILER=$Msvc.compiler; CXX_COMPILER=$Msvc.compiler
    LINKER=$Msvc.linker; AR=$Msvc.archive
    RC_COMPILER=$Msvc.resource; RC_COMPILER_INIT=$Msvc.resource
}
foreach ($Key in $ExpectedTools.Keys) {
    $Prefix = "-DCMAKE_$Key="
    $Values = @($ConfigureArgs | Where-Object { $_.StartsWith($Prefix) })
    if ($Values.Count -ne 1 -or $Values[0] -cne ($Prefix + $ExpectedTools[$Key])) {
        throw "Ninja 未正确传入 MSVC 工具路径 CMAKE_$Key"
    }
}
$Generator='Visual Studio 18 2026'; $CompilerDirectory=''; $ConfigureArgs=@()
. ([scriptblock]::Create($GeneratorNodes[0].Extent.Text))
if ($ConfigureArgs.Count -ne 2 -or $ConfigureArgs[0] -cne '-A' -or $ConfigureArgs[1] -cne 'x64') { throw 'VS 架构参数改变。' }
Write-Output 'package manifest selection and Windows install/test/generator contracts passed'
