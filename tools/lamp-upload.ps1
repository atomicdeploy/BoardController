#requires -Version 7.2
[CmdletBinding()]
param(
    [string]$Image = (Join-Path $PSScriptRoot '../build/lampcontroller/lampcontroller.ino.bin.gz'),
    [string]$RecoveryDirectory,
    [ValidatePattern('^[0-9a-f]{32}$')][string]$ExpectedHash,
    [switch]$MigrateLegacy,
    [string]$TokenFile,
    [switch]$Run
)
$ErrorActionPreference='Stop'
$arguments=@((Join-Path $PSScriptRoot 'lamp-upload.mjs'),(Resolve-Path -LiteralPath $Image).Path)
if (!$Run) { & node @arguments; exit $LASTEXITCODE }
if (!$ExpectedHash -or !$RecoveryDirectory -or !$IsWindows) {
    throw 'Use the backed-up Windows account, -ExpectedHash and -RecoveryDirectory.'
}
& (Join-Path $PSScriptRoot 'lamp.ps1') -Action CheckRestore -RecoveryDirectory $RecoveryDirectory
if ($LASTEXITCODE) {throw 'Restore verification failed'}
function Read-PrivateValue([string]$name) {
    $file=Join-Path $RecoveryDirectory "RayanLamp.$name.dpapi"
    $plain=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $file)), $null, 'CurrentUser')
    try {return [Text.Encoding]::UTF8.GetString($plain)} finally {[Array]::Clear($plain)}
}
$config=(Read-PrivateValue 'config.json') | ConvertFrom-Json
$identity=[regex]::Match($config.info,'(?im)^esp chip id: ([a-f0-9]+)\s*$')
if (!$identity.Success) {throw 'Missing chip identity in backup.'}
$token=$null
if($MigrateLegacy -and $TokenFile){throw 'Choose the legacy source or a session.'}
if($MigrateLegacy){$token=Read-PrivateValue 'admin'}
if($TokenFile){
    $plain=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $TokenFile)),$null,'CurrentUser')
    try {$token=[Text.Encoding]::UTF8.GetString($plain)} finally {[Array]::Clear($plain)}
}
if (($TokenFile -or $MigrateLegacy) -and $token -cnotmatch '^[A-Za-z0-9._~+/-]{16,128}=*$') {throw 'Invalid session record.'}
$archive=[Security.Cryptography.ProtectedData]::Unprotect(
    [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath (Join-Path $RecoveryDirectory 'RayanLamp.restore.bin.dpapi'))),
    $null,'CurrentUser')
$length=$archive.Length
[Array]::Clear($archive)
# Keep private data off process command lines. Only the uploader reads stdin.
@{chip=$identity.Groups[1].Value;token=$token;migrate=[bool]$MigrateLegacy;before=$ExpectedHash;rollback=$length} |
    ConvertTo-Json -Compress | & node @arguments --run
exit $LASTEXITCODE
