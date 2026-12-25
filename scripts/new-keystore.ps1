#requires -Version 5.1
<#
.SYNOPSIS
  生成测试用 PKCS#12 签名证书（tools/gen_test_p12.py）。仅用于本地测试重打包。
.EXAMPLE
  pwsh scripts/new-keystore.ps1
  pwsh scripts/new-keystore.ps1 -Out D:\keys\petit-test.p12 -Password android -Force
#>
[CmdletBinding()]
param(
    [string]$Out = '',
    [string]$Password = '',
    [switch]$Force
)
. (Join-Path $PSScriptRoot 'common.ps1')

if (-not $Out) { $Out = $KeystorePath }
if (-not $Password) { $Password = $KeystorePass }
$py = Resolve-Required 'Python' $Python '设置 PETIT_PYTHON 或 $Python；需要标准库 + cryptography'
if ((Test-Path -LiteralPath $Out) -and -not $Force) { throw "$Out 已存在；要覆盖请加 -Force" }

$tool = Join-Path $PetitRoot 'tools\gen_test_p12.py'
Write-Step "生成测试证书 -> $Out"
Invoke-Native -Exe $py -Label 'gen_test_p12.py' -Arguments @($tool, '--out', $Out, '--password', $Password)
Write-Ok "证书已生成：$Out（口令 $Password；请勿用于正式发布）"
