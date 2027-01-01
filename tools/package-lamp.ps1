#requires -Version 7.2
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Image,[string]$Bridge,[switch]$LanOnly)
$ErrorActionPreference = 'Stop'
$map = [IO.File]::ReadAllText([IO.Path]::ChangeExtension((Resolve-Path -LiteralPath $Image).Path,'map'))
foreach ($entry in @{_FS_start='402f7000'; _FS_end='402fb000'; _EEPROM_start='402fb000'}.GetEnumerator()) {
    if ($map -notmatch ("(?m)^\s+0x0*"+$entry.Value+"\s+(?:PROVIDE \()?"+$entry.Key+" = ")) {
        throw "Unexpected linker layout for $($entry.Key)"
    }
}
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Image))
if ($bytes.Length -lt 4096 -or $bytes[0] -ne 0xe9) { throw 'Expected an ESP8266 sketch' }
$stream = [IO.MemoryStream]::new()
$gzip = [IO.Compression.GZipStream]::new($stream,[IO.Compression.CompressionLevel]::SmallestSize,$true)
try { $gzip.Write($bytes) } finally { $gzip.Dispose() }
$archive = $stream.ToArray()
# The OTA request includes a multipart envelope. Leave a further sector for the updater.
$free = 0xf7000 - [Math]::Ceiling($bytes.Length/4096)*4096
$indirect = $archive.Length + 8192 -gt $free
if ($indirect) {
    if ($LanOnly -or !$Bridge -or !(Test-Path -LiteralPath $Bridge -PathType Leaf)) {
        throw 'Not enough space for direct OTA. First build --lan-only to retain a verified return image.'
    }
    & node (Join-Path $PSScriptRoot 'lamp-bridge.mjs') $Bridge $free $archive.Length
    if ($LASTEXITCODE) {throw 'No verified two-step OTA route.'}
}
$ota = "$Image.gz"
$md5 = { param($value) [Convert]::ToHexString([Security.Cryptography.MD5]::HashData($value)).ToLowerInvariant() }
$name = [IO.Path]::GetFileName($ota)
[IO.File]::WriteAllBytes($ota,$archive)
[IO.File]::WriteAllLines("$ota.md5",@("$( & $md5 $bytes ) *$name","$( & $md5 $archive ) *$name (compressed)"))
Write-Host "lampcontroller  |  $($bytes.Length) bytes raw  |  $($archive.Length) bytes OTA  |  $free bytes staging"

if ($LanOnly -and $Bridge) {
    New-Item -ItemType Directory -Force (Split-Path -Parent $Bridge) | Out-Null
    Copy-Item -LiteralPath $ota -Destination $Bridge
    Copy-Item -LiteralPath "$ota.md5" -Destination "$Bridge.md5"
}
