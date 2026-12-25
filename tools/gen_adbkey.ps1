param([string]$OutDir = (Join-Path $env:USERPROFILE '.android'))

$ErrorActionPreference = 'Stop'

function Enc-Len([int]$n) {
    if ($n -lt 128) { return [byte[]]@($n) }
    elseif ($n -lt 256) { return [byte[]]@(0x81, [byte]$n) }
    else { return [byte[]]@(0x82, [byte](($n -shr 8) -band 0xFF), [byte]($n -band 0xFF)) }
}
function Enc-Int([byte[]]$b) {
    $i = 0
    while ($i -lt ($b.Length - 1) -and $b[$i] -eq 0) { $i++ }
    $v = $b[$i..($b.Length - 1)]
    if (($v[0] -band 0x80) -ne 0) { $v = [byte[]](@(0) + $v) }
    $out = New-Object System.Collections.Generic.List[byte]
    $out.Add(0x02)
    $out.AddRange([byte[]](Enc-Len $v.Length))
    $out.AddRange([byte[]]$v)
    return $out.ToArray()
}

$rsa = [System.Security.Cryptography.RSA]::Create(2048)
$p = $rsa.ExportParameters($true)
$n = $p.Modulus
$nLE = [byte[]]$n.Clone(); [Array]::Reverse($nLE)
$n0 = [BitConverter]::ToUInt32($nLE, 0)
$mod = [System.Numerics.BigInteger]::Parse('4294967296')
$inv = [System.Numerics.BigInteger]::ModPow([System.Numerics.BigInteger]::new([uint64]$n0), $mod - 1, $mod)
$n0inv = [uint32](($mod - $inv) % $mod)
$nb = New-Object byte[] ($nLE.Length + 1); [Array]::Copy($nLE, 0, $nb, 0, $nLE.Length)
$N = [System.Numerics.BigInteger]::new($nb)
$two = [System.Numerics.BigInteger]::Pow(2, 4096)
$rr = [System.Numerics.BigInteger]::Remainder($two, $N)
$rrB = $rr.ToByteArray()
$rr256 = New-Object byte[] 256
[Array]::Copy($rrB, 0, $rr256, 0, [Math]::Min(256, $rrB.Length))
$buf = New-Object byte[] 524
[BitConverter]::GetBytes([uint32]64).CopyTo($buf, 0)
[BitConverter]::GetBytes([uint32]$n0inv).CopyTo($buf, 4)
$nLE.CopyTo($buf, 8)
$rr256.CopyTo($buf, 264)
[BitConverter]::GetBytes([uint32]65537).CopyTo($buf, 520)
$pub = [Convert]::ToBase64String($buf)

# Build PKCS#1 RSAPrivateKey DER
$body = New-Object System.Collections.Generic.List[byte]
$body.AddRange([byte[]](Enc-Int ([byte[]]@(0))))
$body.AddRange([byte[]](Enc-Int $p.Modulus))
$body.AddRange([byte[]](Enc-Int $p.Exponent))
$body.AddRange([byte[]](Enc-Int $p.D))
$body.AddRange([byte[]](Enc-Int $p.P))
$body.AddRange([byte[]](Enc-Int $p.Q))
$body.AddRange([byte[]](Enc-Int $p.DP))
$body.AddRange([byte[]](Enc-Int $p.DQ))
$body.AddRange([byte[]](Enc-Int $p.InverseQ))
$b = $body.ToArray()
$der = New-Object System.Collections.Generic.List[byte]
$der.Add(0x30)
$der.AddRange([byte[]](Enc-Len $b.Length))
$der.AddRange($b)
$b64 = [Convert]::ToBase64String($der.ToArray())
$sb = New-Object System.Text.StringBuilder
[void]$sb.Append("-----BEGIN RSA PRIVATE KEY-----`n")
for ($i = 0; $i -lt $b64.Length; $i += 64) {
    $len = [Math]::Min(64, $b64.Length - $i)
    [void]$sb.Append($b64.Substring($i, $len) + "`n")
}
[void]$sb.Append("-----END RSA PRIVATE KEY-----`n")
$pem = $sb.ToString()

$dir = $OutDir
New-Item -ItemType Directory -Force $dir | Out-Null
[IO.File]::WriteAllText("$dir\adbkey", $pem)
[IO.File]::WriteAllText("$dir\adbkey.pub", $pub)
"wrote adbkey $((Get-Item "$dir\adbkey").Length) pub $((Get-Item "$dir\adbkey.pub").Length)"
