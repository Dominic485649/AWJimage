#Requires -Version 7.2
param([Parameter(Mandatory)][string] $Program)
$ErrorActionPreference = 'Stop'
$utf8 = [Text.UTF8Encoding]::new($false, $true)
function Assert-Contract([bool] $Condition, [string] $Details) {
    if (!$Condition) { throw $Details }
}
function Invoke-Frame([string[]] $Argv, [byte[]] $Frame = @(), [int] $Columns = 100, [switch] $CloseReader, [Threading.EventWaitHandle] $Cancellation, [switch] $BlockWriter) {
    $start = [Diagnostics.ProcessStartInfo]::new($Program)
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardInput = $start.RedirectStandardError = $start.RedirectStandardOutput = $true
    $start.StandardErrorEncoding = $utf8
    $start.StandardInputEncoding = $utf8
    $start.Environment['COLUMNS'] = "$Columns"
    foreach ($arg in $Argv) { $start.ArgumentList.Add($arg) }
    $p = [Diagnostics.Process]::Start($start)
    $out = [IO.MemoryStream]::new()
    try {
        if ($CloseReader) { $p.StandardOutput.Close() }
        elseif (!$BlockWriter) { $read = $p.StandardOutput.BaseStream.CopyToAsync($out) }
        $err = $p.StandardError.ReadToEndAsync()
        if ($Frame.Length) { $p.StandardInput.BaseStream.Write($Frame) }
        if (!$Cancellation -or $BlockWriter) { $p.StandardInput.Close() }
        if ($Cancellation) {
            Start-Sleep -Milliseconds 350
            $null = $Cancellation.Set()
        }
        if (!$p.WaitForExit(30000)) { $p.Kill(); throw "Timeout $Argv" }
        if (!$CloseReader -and !$BlockWriter) { $read.GetAwaiter().GetResult() | Out-Null }
        $message = $err.GetAwaiter().GetResult()
        Assert-Contract (!$message.Contains([char]27)) "ANSI on redirected stderr $Argv"
        return [pscustomobject]@{ Data=$out.ToArray(); Code=$p.ExitCode; ErrorText=$message }
    } finally { $p.Dispose(); $out.Dispose() }
}
function Get-PlainText($Response) {
    $s = $utf8.GetString($Response.Data)
    Assert-Contract (!$s.Contains([char]0xfeff) -and !$s.Contains([char]27)) 'Redirected text has BOM or ANSI'
    return $s
}
foreach ($lang in 'zh','en') {
    $short = Get-PlainText (Invoke-Frame @('-h','--lang',$lang))
    Assert-Contract ($short -ceq (Get-PlainText (Invoke-Frame @('--lang',$lang,'--help')))) 'Language order'
    $all = Get-PlainText (Invoke-Frame @('--help-all','--lang',$lang) -Columns 48)
    Assert-Contract ($short.Contains('--gainmap') -and !$short.Contains('--stdin-scrgb')) 'Common options'
    Assert-Contract ($all.Contains('--stdin-scrgb') -and $all.Contains('{name}') -and
        $all -notmatch 'WGC|--studio-|--jpeg-xyb|--jpeg-hdr') 'Full options'
    $label = if ($lang -eq 'zh') {'显示常用选项'} else {'Show common options'}
    Assert-Contract ($short.Contains('  -h, --help'.PadRight(30) + $label)) 'Help column'
    Assert-Contract ($all -match '(?m)^  --no-experimental-clamped-grid-padding\r?\n {30}\S') 'Long option hanging indent'
    $line = [string]($short -split '\r?\n' | Where-Object { $_.StartsWith('  -i, --input') } | Select-Object -First 1)
    $width = ($line -replace '[\u3000-\u9fff\uff00-\uffef]', '##')
    Assert-Contract ($width -match '^.{30}\S' -and $width[29] -eq ' ') "CJK option width $line"
    foreach ($l in $all -split '\r?\n') {
        if ($l.StartsWith('  ')) {
            Assert-Contract (($l -replace '[\u3000-\u9fff\uff00-\uffef]', '##').Length -le 48) "Wrapping $l"
        }
    }
}
Assert-Contract ((Get-PlainText (Invoke-Frame @('-v'))) -match '^AWJimage ') 'Version'
Assert-Contract ((Invoke-Frame @('--help','--lang','xx')).Code -ne 0) 'Invalid language after help'
Assert-Contract ((Invoke-Frame @('--help','--jobs','1')).Code -ne 0) 'Unknown argument after help'
$conflict = Invoke-Frame @('--stdout-scrgb','--help')
Assert-Contract ($conflict.Code -ne 0 -and !$conflict.Data.Length) 'Help leaked to the binary stream'
foreach ($legacy in '--jpeg-hdr','--jpg-hdr','--jpeg-xyb','--avif-color-representation','--summary',
    '--jobs','--sampling','--bit-depth','--444','--visual_quality','--stdin-wgc-rgba16f') {
    $r = Invoke-Frame @($legacy,'1','--lang','en')
    Assert-Contract ($r.Code -ne 0 -and ((Get-PlainText $r)+$r.ErrorText) -match 'Unknown') "Obsolete option $legacy"
}
foreach ($v in '0','-1','5.1','q90','1e2') {
    foreach ($k in '-q','--visual-quality') {
        $r = Invoke-Frame @('--stdin-scrgb','2x1','-o','-',$k,$v,'--lang','en')
        Assert-Contract ($r.Code -ne 0 -and !$r.Data.Length -and $r.ErrorText -match 'integer') "Invalid $k $v ($($r.ErrorText))"
    }
}
Write-Output 'PASS bilingual help, columns, UTF-8, canonical options and validation'
Add-Type @'
public static class AwjHalf {
    public static byte[] Pack(float[] v) {
        var b = new byte[2*v.Length];
        for (int i=0;i<v.Length;++i) System.BitConverter.GetBytes((System.Half)v[i]).CopyTo(b,2*i);
        return b;
    }
    public static float Read(byte[] b,int i) => (float)System.BitConverter.ToHalf(b,2*i);
}
'@
$frame = [AwjHalf]::Pack(@(-0.125, 1.0, 2.5375, 0.4, 10.0, 0.125, 0.25, 0.0))
$raw = @('--stdin-scrgb','2x1','--stdout-scrgb','--lang','en')
foreach ($range in 'hdr','sdr','auto') {
    $r = Invoke-Frame ($raw + @('--in-range',$range)) $frame
    Assert-Contract ($r.Code -eq 0 -and [Convert]::ToHexString($r.Data) -eq [Convert]::ToHexString($frame)) "FP16 $range $($r.ErrorText)"
}
$white = [AwjHalf]::Pack(@(1,1,1,1,0,0,0,0.5))
$automatic = Invoke-Frame ($raw + @('--out-range','hdr')) $white
Assert-Contract ($automatic.Code -eq 0 -and $automatic.Data.Length -eq 16) 'Auto range read failed'
$value = [AwjHalf]::Read($automatic.Data, 0)
Assert-Contract ($value -eq 1 -or [Math]::Abs($value - 2.5375) -lt 0.002) 'Auto white scale'
Write-Output "Auto input with HDR output, linear white $value"
$r = Invoke-Frame ($raw + @('--in-range','sdr','--out-range','hdr')) $white
Assert-Contract ($r.Code -eq 0 -and [Math]::Abs([AwjHalf]::Read($r.Data,0)-2.5375) -lt 0.002 -and
    [AwjHalf]::Read($r.Data,7) -eq 0.5) '80 to 203 nit reference white or alpha'
$r = Invoke-Frame ($raw + @('--in-range','hdr','--out-range','hdr')) $white
Assert-Contract ($r.Code -eq 0 -and [AwjHalf]::Read($r.Data,0) -eq 1) 'Explicit HDR must keep absolute brightness'
$r = Invoke-Frame ($raw + @('--in-range','hdr','--out-range','sdr')) $frame
Assert-Contract ($r.Code -eq 0 -and $r.Data.Length -eq 16 -and [AwjHalf]::Read($r.Data,4) -le 1 -and
    [AwjHalf]::Read($r.Data,3) -eq [AwjHalf]::Read($frame,3)) 'HDR to SDR'
foreach ($n in 15,17) {
    $r = Invoke-Frame $raw ([byte[]]::new($n))
    Assert-Contract ($r.Code -ne 0 -and !$r.Data.Length) "Invalid payload size $n"
}
foreach ($dim in '1x0','-1x3','4294967295x4294967295','8192x8192') {
    $r = Invoke-Frame @('--stdin-scrgb',$dim,'--stdout-scrgb','--memory','64MiB','--lang','en')
    Assert-Contract ($r.Code -ne 0 -and !$r.Data.Length -and $r.ErrorText -notmatch 'truncated') "Dimension/budget $dim"
}
if ($IsWindows) {
    $name = "Local\AWJFrameCancel-$PID"
    $event = [Threading.EventWaitHandle]::new($false, [Threading.EventResetMode]::ManualReset, $name)
    try {
        # Leave stdin open and empty. A cancel signal must interrupt the blocked reader.
        $r = Invoke-Frame ($raw + @('--studio-cancel-event',$name)) -Cancellation $event
        Assert-Contract ($r.Code -ne 0 -and !$r.Data.Length -and $r.ErrorText -match 'cancel') "Read cancellation $($r.ErrorText)"
        $null = $event.Reset()
        $r = Invoke-Frame @('--stdin-scrgb','256x256','--in-range','sdr','--stdout-scrgb','--lang','en',
            '--studio-cancel-event',$name) ([byte[]]::new(256*256*8)) -Cancellation $event -BlockWriter
        Assert-Contract ($r.Code -ne 0 -and $r.ErrorText -match 'cancel') "Write cancellation $($r.ErrorText)"
    } finally { $event.Dispose() }
}
$r = Invoke-Frame $raw $frame -CloseReader
Assert-Contract ($r.Code -ne 0) 'Broken pipe not reported'
foreach ($q in 1,101) {
    $r = Invoke-Frame @('--stdin-scrgb','2x1','--in-range','sdr','-o','-','-f','avif','--speed','10','-q',"$q") $white
    Assert-Contract ($r.Code -eq 0 -and [Text.Encoding]::ASCII.GetString($r.Data,4,4) -eq 'ftyp') "AVIF stdout $($r.ErrorText)"
}
$r = Invoke-Frame @('--stdin-scrgb','2x1','--in-range','sdr','-o','-','-f','png') $white
Assert-Contract ($r.Code -eq 0 -and [Convert]::ToHexString($r.Data) -match '^89504E470D0A1A0A.*49454E44AE426082$') 'PNG stdout framing'
Write-Output 'PASS scRGB FP16, white, alpha, range, length, budget, cancellation, broken pipe, AVIF/PNG stdout'
