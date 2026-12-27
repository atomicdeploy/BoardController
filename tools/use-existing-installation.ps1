# Source in a dedicated build shell for an in-place upgrade only.
# Read only the published product name from the last pre-rename tree.
[CmdletBinding()]
param()
$priorRevision = '2ce7c3ec065383530e3ca5a0bdc1377ae246b7cf'
$priorManifest = & git -C $PSScriptRoot show "${priorRevision}:interfaces/client-release.json"
if ($LASTEXITCODE -ne 0) { throw 'Existing installations require the original Git history. Use a full clone.' }
$priorProduct = ($priorManifest -join "`n" | ConvertFrom-Json).product
if ($priorProduct -cnotmatch '^([A-Z][a-z]{2,8})Controller$') { throw 'Unexpected installation identity.' }
$priorPrefix = $Matches[1].ToLowerInvariant()
$env:BOARD_INSTALLATION_NAME = $priorProduct
$env:BOARD_STORAGE_PREFIX = $priorPrefix
$env:BOARD_STORAGE_PRODUCT = $priorProduct.ToLowerInvariant()
$env:BOARD_ANDROID_PACKAGE = "ir.digitalogic.$priorPrefix.$($env:BOARD_STORAGE_PRODUCT)"
Write-Host 'Using the existing installation identity in this shell. Keep the original Android signing key.'
