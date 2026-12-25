#requires -Version 5.1
<#
.SYNOPSIS
  ECJ 编译 src/java/naiwa/Overlay.java -> build/java/classes -> jar -> d8 -> build/java/dex/classes.dex
.DESCRIPTION
  d8 必须吃进全部 class（含 Overlay$N.class）；这里先把 classes 目录打成 classes.jar 再整体交给 d8，
  避免命令行过长或漏掉内部类。
#>
[CmdletBinding()]
param()

. (Join-Path $PSScriptRoot 'common.ps1')

$java    = Resolve-Required 'java.exe' $JavaExe '安装 JDK 17/21 并设置 JAVA_HOME，或在 config\env.local.ps1 里设置 $JavaExe'
$py      = Resolve-Required 'Python' $Python '设置 PETIT_PYTHON 或 $Python（用于把 class 目录打成 jar）'
$ecj     = Resolve-Required 'ecj.jar'  $EcjJar  '从 Maven Central 下载 org.eclipse.jdt:ecj 的 jar 放到 vendor\tools\ecj.jar，或在 config\env.local.ps1 里设置 $EcjJar'
$androidJar = Resolve-Required 'android.jar' $AndroidJar '安装 SDK Platform 34（platforms\android-34\android.jar），或设置 $AndroidJar'
$d8      = Resolve-Required 'd8.bat'   $D8     '安装 Android SDK build-tools 34.0.0，或设置 $BuildToolsVersion / $AndroidSdk'
$javaRoot = Join-Path $PetitRoot 'src\java'
$src     = Resolve-Required 'Overlay.java' (Join-Path $javaRoot 'naiwa\Overlay.java')
$sources = @(Get-ChildItem -LiteralPath $javaRoot -Recurse -Filter '*.java' -File | Sort-Object FullName | ForEach-Object { $_.FullName })

$work     = Join-Path $PetitRoot 'build\java'
$classes  = Join-Path $work 'classes'
$dexOut   = Join-Path $work 'dex'
$classJar = Join-Path $work 'classes.jar'

# 让 d8.bat 能用上同一套 JDK（它内部调用 PATH 里的 java）
$javaDir = Split-Path -Parent $java
$env:PATH = "$javaDir;$env:PATH"

if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
New-Item -ItemType Directory -Force $classes, $dexOut | Out-Null

Write-Step ("ECJ 编译 {0} 个源文件 -> {1}" -f $sources.Count, $classes)
$ecjArgs = @(
    '-jar', $ecj,
    '-nowarn', '-proc:none',
    '-encoding', 'UTF-8',
    '-source', '1.8', '-target', '1.8',
    '-cp', $androidJar,
    '-d', $classes
) + $sources
Invoke-Native -Exe $java -Label 'ecj' -Arguments $ecjArgs

$classFiles = @(Get-ChildItem -Path $classes -Filter '*.class' -Recurse -File)
if ($classFiles.Count -eq 0) { throw "ECJ 没有产出任何 class（检查 $classes）" }
if (-not (Test-Path -LiteralPath (Join-Path $classes 'naiwa\Overlay.class'))) { throw "缺少 naiwa\Overlay.class" }
if (-not (Test-Path -LiteralPath (Join-Path $classes 'naiwa\feature\FeatureRegistry.class'))) { throw "缺少 naiwa\feature\FeatureRegistry.class" }
$innerCount = @($classFiles | Where-Object { $_.Name -match '^Overlay\$\d+\.class$' }).Count
Write-Step ("class 总数 {0}（其中匿名/内部类 Overlay`$N.class 共 {1} 个）" -f $classFiles.Count, $innerCount)

Write-Step "打包 $classJar（用 Python zipfile，不依赖 jar.exe）"
$packCode = 'import os,sys,zipfile; root,out=sys.argv[1],sys.argv[2]; z=zipfile.ZipFile(out,"w",zipfile.ZIP_DEFLATED); [z.write(os.path.join(dp,f), os.path.relpath(os.path.join(dp,f),root).replace(os.sep,"/")) for dp,_,fs in os.walk(root) for f in sorted(fs)]; z.close()'
Invoke-Native -Exe $py -Label 'pack classes.jar' -Arguments @('-c', $packCode, $classes, $classJar)
if (-not (Test-Path -LiteralPath $classJar)) { throw "未生成 $classJar" }

Write-Step "d8 dex（min-api $AndroidApi）-> $dexOut"
Invoke-Native -Exe $d8 -Label 'd8' -Arguments @('--lib', $androidJar, '--min-api', "$AndroidApi", '--output', $dexOut, $classJar)

$dex = Join-Path $dexOut 'classes.dex'
if (-not (Test-Path -LiteralPath $dex)) { throw "d8 没有产出 $dex" }
$bytes = [IO.File]::ReadAllBytes($dex)
# DEX 魔数：'d' 'e' 'x' 0x0A <三位版本号 ASCII> 0x00（例如 dex\n039\0）
if ($bytes.Length -lt 8 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 3) -ne 'dex' -or $bytes[3] -ne 0x0A -or $bytes[7] -ne 0x00) {
    throw "$dex 不是有效的 dex 文件"
}
# 已知坑：漏掉 Overlay$N.class 会在运行期 NoClassDefFoundError，这里在构建期给出提示
if ($innerCount -eq 0) { Write-Warn '源码里没有检测到 Overlay$N.class；若真机报 NoClassDefFoundError 请检查 ECJ 参数' }
Write-Ok ("classes.dex  {0:N0} bytes  sha256={1}" -f $bytes.Length, (Get-FileSha256 $dex))
