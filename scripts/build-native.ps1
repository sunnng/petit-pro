#requires -Version 5.1
<#
.SYNOPSIS
  用 NDK r28c 的 aarch64-linux-android<api>-clang 编译 src/native/wrapper.c -> build/native/libmain.so
#>
[CmdletBinding()]
param()

. (Join-Path $PSScriptRoot 'common.ps1')

& (Join-Path $PSScriptRoot 'check-guards.ps1')

$src = Resolve-Required 'wrapper.c' (Join-Path $PetitRoot 'src\native\wrapper.c')
$clang = Resolve-Required 'NDK clang' $Clang '把 NDK r28c 解压到 vendor\ndk\android-ndk-r28c，或在 config\env.local.ps1 里设置 $NdkRoot'
if (-not $clang.EndsWith('.cmd')) {
    $cmdShim = "$clang.cmd"
    if (Test-Path -LiteralPath $cmdShim) { $clang = $cmdShim }
}

$outDir = Join-Path $PetitRoot 'build\native'
New-Item -ItemType Directory -Force $outDir | Out-Null
$out = Join-Path $outDir 'libmain.so'
if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Force }

Write-Step "编译 $(Split-Path -Leaf $src) -> $out"
Invoke-Native -Exe $clang -Label 'clang' -Arguments @('-fPIC', '-shared', '-O2', '-o', $out, $src, '-llog', '-ldl')

if (-not (Test-Path -LiteralPath $out)) { throw "clang 未产出 $out" }
$bytes = [IO.File]::ReadAllBytes($out)
if ($bytes.Length -lt 20 -or $bytes[0] -ne 0x7F -or $bytes[1] -ne 0x45 -or $bytes[2] -ne 0x4C -or $bytes[3] -ne 0x46) {
    throw "$out 不是有效的 ELF 文件"
}
if ([BitConverter]::ToUInt16($bytes, 18) -ne 0xB7) {
    throw "$out 不是 AArch64 ELF（e_machine=$([BitConverter]::ToUInt16($bytes, 18))）"
}
Write-Ok ("libmain.so  {0:N0} bytes  sha256={1}" -f $bytes.Length, (Get-FileSha256 $out))
