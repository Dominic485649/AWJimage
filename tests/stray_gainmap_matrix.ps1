#Requires -Version 7.4
# Opt-in integration test. Pass the original 2560x1600 Stray JXR and a fresh directory.
param(
  [Parameter(Mandatory)][string] $App,
  [Parameter(Mandatory)][string] $Probe,
  [Parameter(Mandatory)][string] $Source,
  [Parameter(Mandatory)][string] $Directory,
  [ValidateRange(1,128)][int] $Threads=6
)
$ErrorActionPreference='Stop'
$dir=(New-Item -Path $Directory -ItemType Directory).FullName
$hash=(Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash
$hash | Set-Content -LiteralPath "$dir/source.sha256" -Encoding utf8NoBOM
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
public static class ScrgbMetrics {
  static double Light(ReadOnlySpan<Half> data,int i) => 80.0*(.2126*(float)data[i]+.7152*(float)data[i+1]+.0722*(float)data[i+2]);
  public static double[] Compare(byte[] original,byte[] output){
    if(original.Length!=output.Length||output.Length!=2560*1600*8)throw new Exception("Invalid frame length");
    var a=MemoryMarshal.Cast<byte,Half>(original.AsSpan());
    var b=MemoryMarshal.Cast<byte,Half>(output.AsSpan());
    double peak=0,sum=0,err=0,peakRef=0,sumRef=0,high=0,highRef=0;int count=0;
    for(int i=0;i<b.Length;i+=4) {
      double y=Light(b,i),refY=Light(a,i);
      if(!double.IsFinite(y)) throw new Exception("Nonfinite");
      peak=Math.Max(peak,y);sum+=y;err+=Math.Abs(y-refY);
      peakRef=Math.Max(peakRef,refY);sumRef+=refY;
      if(refY>203) {count++;high+=y;highRef+=refY;}
    }
    return new[]{sumRef*4/a.Length,peakRef,sum*4/b.Length,peak,err*4/b.Length,highRef/count,high/count};
  }
}
'@
& $App -i $Source --stdout-scrgb > "$dir/reference.raw" 2> "$dir/reference.log"
if($LASTEXITCODE){throw (Get-Content "$dir/reference.log" -Raw)}
$ref=[IO.File]::ReadAllBytes("$dir/reference.raw")
$table=@()
foreach($kind in 'jpg-yuv','jpg-xyb','avif-yuv','jxl-xyb') {
  $format,$color=$kind.Split('-')
  $extra=if($format -in 'avif','jxl'){@('--speed','8')}else{@()}
  foreach($mode in 'off','auto-1/16','auto-1/4','auto-full','force-1/16','force-1/4','force-full') {
    $id="$kind-$mode".Replace('/','_')
    $out=(New-Item -ItemType Directory -Force -Path "$dir/$id").FullName
    $sw=[Diagnostics.Stopwatch]::StartNew()
    & $App -i $Source -o $out -m $id -f $format --color $color -t $Threads --gainmap $mode --log @extra *> "$out/encode.txt"
    $elapsed=$sw.Elapsed.TotalSeconds
    if ($LASTEXITCODE) {Write-Output "$id ENCODE FAILED"; Get-Content "$out/encode.txt" -Tail 4; continue}
    $report=Import-Csv -LiteralPath "$out/log/summery.csv"
    $file="$out/$id.$format"
    $xyb = $false
    if ($format -eq 'jpg') {
      # SOF describes component layout. The color profile establishes the XYB transform.
      $jpg = [IO.File]::ReadAllBytes($file)
      $text = [Text.Encoding]::Latin1.GetString($jpg)
      $icc = $text.IndexOf("ICC_PROFILE", [StringComparison]::Ordinal)
      if ($icc -ge 0) {
        $profileLength = 256 * [int]$jpg[$icc-2] + $jpg[$icc-1] - 16
        $xyb = [Text.Encoding]::BigEndianUnicode.GetString($jpg, $icc+14, $profileLength).Contains('XYB_Per')
      }
      if ($xyb -ne ($color -eq 'xyb')) { throw "$id does not match the selected color profile" }
      $dual = $text.Contains('urn:iso:std:iso:ts:21496:-1') -and $text.Contains("MPF")
      if ($dual -ne ($mode -ne 'off')) { throw "$id invalid ISO or MPF markers" }
    }
    $inspect = & $probe --inspect-gainmap $file
    if($LASTEXITCODE) { throw "$id Could not inspect the saved container: $inspect" }
    $divisor = if ($mode -eq 'off' -or ($format -ne 'jpg' -and $mode.StartsWith('auto'))) {0} elseif($mode.EndsWith('1/16')) {4} elseif ($mode.EndsWith('1/4')) {2} else {1}
    $expect = if($divisor) {"2560 1600 $(2560/$divisor) $(1600/$divisor)"} else {'2560 1600 0 0'}
    if ($inspect -ne $expect) { throw "$id expected $expect got $inspect" }
    if($divisor -and ($report.gain_map_width -ne "$(2560/$divisor)" -or $report.gain_map_height -ne "$(1600/$divisor)")){throw "$id report dimensions"}
    foreach ($p in "$out/log/awj.log","$out/log/summery.csv") {
      $bytes=[IO.File]::ReadAllBytes($p)
      $text=[Text.UTF8Encoding]::new($false,$true).GetString($bytes)
      if ($text.StartsWith([string][char]0xfeff,[StringComparison]::Ordinal) -or $text.Contains([char]27)) {throw "BOM or ANSI $p"}
    }
    $sw.Restart()
    & $App -i $file --stdout-scrgb -t $Threads > "$dir/recovered.raw" 2> "$out/decode.txt"
    if ($LASTEXITCODE) {Write-Output "$id DECODE FAILED";Get-Content "$out/decode.txt";continue}
    $decodeSeconds = $sw.Elapsed.TotalSeconds
    $metrics=[ScrgbMetrics]::Compare($ref,[IO.File]::ReadAllBytes("$dir/recovered.raw"))
    $row=[pscustomobject]@{
      name=$id
      mode=$mode
      format=$format
      color=$report.applied_color_representation
      xyb_icc=$xyb
      bits=$report.applied_bit_depth
      quality=$report.quality
      threads=$report.encoder_threads
      parsed=$inspect
      gain=$report.gain_map_generated
      width=$report.gain_map_width
      height=$report.gain_map_height
      bytes=(Get-Item -LiteralPath $file).Length
      seconds=[Math]::Round($elapsed,3)
      encode_seconds=$report.encode_seconds
      readback_seconds=[Math]::Round($decodeSeconds,3)
      ref_mean=$metrics[0]
      ref_peak=$metrics[1]
      mean=$metrics[2]
      peak=$metrics[3]
      mae=$metrics[4]
      ref_highlight=$metrics[5]
      highlight=$metrics[6]
    }
    $table+=$row
    $table|Export-Csv "$dir/results.csv" -Encoding utf8NoBOM
    Write-Output "$id $($row.width)x$($row.height) $($row.bytes) bytes $($row.peak) nit"
  }
}
if ((Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash -ne $hash) {throw "Input hash changed"}
if($table.Count -ne 28){throw "Only $($table.Count) passes"}
