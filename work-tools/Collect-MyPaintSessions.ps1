[CmdletBinding()]
param(
    [string]$Root = (Get-Location).Path,
    [string]$Destination = 'Submission\ai_sessions',
    [datetime]$From,
    [datetime]$To,
    [string[]]$AdditionalTerms = @()
)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath $Root).Path
if (-not [IO.Path]::IsPathRooted($Destination)) { $Destination = Join-Path $project $Destination }
$sessionBase = Join-Path $env:USERPROFILE '.codex'
$arguments = @((Join-Path $PSScriptRoot 'session_export.py'), '--root', $project,
    '--dest', $Destination, '--source', $sessionBase)
if ($PSBoundParameters.ContainsKey('From')) { $arguments += @('--since', $From.ToString('yyyy-MM-dd')) }
if ($PSBoundParameters.ContainsKey('To')) { $arguments += @('--until', $To.ToString('yyyy-MM-dd')) }
foreach ($term in $AdditionalTerms) { $arguments += @('--term', $term) }
& python @arguments
if ($LASTEXITCODE -ne 0) { throw 'Session export requires review. See the count report above.' }
