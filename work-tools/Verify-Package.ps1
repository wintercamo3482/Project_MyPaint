[CmdletBinding()]
param([switch]$VerificationOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$package = Join-Path $root 'Submission'
$taskDir = Join-Path $root '.work'
$statePath = Join-Path $taskDir 'package-source-manifest.json'
$state = @{}
if (Test-Path -LiteralPath $statePath) {
    (Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json).PSObject.Properties |
        ForEach-Object { $state[$_.Name] = $_.Value }
}
$files = @(Get-Item -LiteralPath (Join-Path $root 'MyPaint.sln'),(Join-Path $root 'README.md'))
$files += @(Get-ChildItem -File -Recurse -LiteralPath (Join-Path $root 'MyPaint') |
    Where-Object { $_.Extension -in '.h','.cpp','.rc','.rc2','.ico','.vcxproj','.filters','.manifest' })
$files += @(Get-ChildItem -File -LiteralPath (Join-Path $root 'verification') |
    Where-Object { $_.Extension -in '.cpp','.h','.py','.md' -and $_.Name -notlike 'Render*' })
if ($VerificationOnly) {
    $files = @($files | Where-Object { $_.Extension -eq '.md' -or $_.Directory.Name -eq 'verification' })
}
foreach ($file in $files) {
    $relative = $file.FullName.Substring($root.Length + 1)
    $target = Join-Path $package $relative
    $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    if (Test-Path -LiteralPath $target) {
        $existing = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash
        if ($hash -eq $existing) { $state[$relative] = $hash; continue }
        if ($existing -ne $state[$relative]) { throw "Locally modified submission file: $relative" }
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $target
    $state[$relative] = $hash
}
foreach ($name in 'RenderBaseline.py','RenderCapture.cpp','RenderDiagnostics.cpp','RenderFrames.py') {
    $relative = Join-Path 'verification' $name
    $previous = Join-Path $package $relative
    if ($state.ContainsKey($relative) -and (Test-Path -LiteralPath $previous -PathType Leaf)) {
        if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne $state[$relative]) {
            throw "Locally modified verification file: $relative"
        }
        Remove-Item -LiteralPath $previous
        $state.Remove($relative)
    }
}
$state | ConvertTo-Json | Set-Content -LiteralPath $statePath -Encoding UTF8
if ($VerificationOnly) { return }
$vswhere = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATLMFC -property installationPath
if (-not $vs) { throw 'Visual Studio x64 MFC toolset is required.' }
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$checkDir = Join-Path $taskDir ('package-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $checkDir | Out-Null
Push-Location $package
try {
    $lines = @(& MSBuild.exe .\MyPaint.sln /t:Rebuild /m /nologo /v:minimal /p:Configuration=Release /p:Platform=x64 "/p:IntDir=$checkDir\obj/" 2>&1)
    $rc = $LASTEXITCODE
    $lines | ForEach-Object { $_.ToString().Replace($root,'[PROJECT_ROOT]') }
    if ($rc -ne 0) { throw 'Release build failed' }
    $items = @(Get-ChildItem -LiteralPath .\Release -Force -ErrorAction Stop)
    if ($items.Count -ne 1 -or $items[0].PSIsContainer -or $items[0].Name -cne 'MyPaint.exe') {
        throw 'Release output must contain MyPaint.exe only'
    }
    & dumpbin.exe /nologo /dependents .\Release\MyPaint.exe
    if ($LASTEXITCODE -ne 0) { throw 'Dependency inspection failed' }
    $testFile = Join-Path $checkDir 'model_tests.exe'
    & cl.exe /nologo /utf-8 /std:c++14 /MT /EHsc /O2 /DPAINT_MODEL_STANDALONE .\MyPaint\PaintModel.cpp .\verification\model_tests.cpp "/Fo$checkDir/" "/Fe$testFile"
    if ($LASTEXITCODE -ne 0) { throw 'Model test build failed' }
    & $testFile
    if ($LASTEXITCODE -ne 0) { throw 'Model conformance test failed' }
    $codecDir = Join-Path $checkDir 'codecs'
    New-Item -ItemType Directory -Path $codecDir | Out-Null
    $codecExe = Join-Path $codecDir 'codecs.exe'
    & cl.exe /nologo /utf-8 /std:c++14 /MT /EHsc /O2 /D_UNICODE /DUNICODE .\MyPaint\PaintModel.cpp .\MyPaint\PaintIO.cpp .\verification\Codecs.cpp "/Fo$codecDir/" "/Fe$codecExe" /link /subsystem:console
    if ($LASTEXITCODE -ne 0) { throw 'Codec test build failed' }
    Push-Location $codecDir
    try {
        & $codecExe
        if ($LASTEXITCODE -ne 0) { throw 'Codec conformance test failed' }
    } finally { Pop-Location }
    $standalone = Join-Path $checkDir 'standalone'
    New-Item -ItemType Directory -Path $standalone | Out-Null
    Copy-Item -LiteralPath .\Release\MyPaint.exe -Destination $standalone
    $sha = (Get-FileHash -LiteralPath .\Release\MyPaint.exe -Algorithm SHA256).Hash
    Write-Output "Submission source files $($files.Count); output MyPaint.exe; SHA256 $sha"
    Set-Content -LiteralPath (Join-Path $taskDir 'current-standalone.txt') -Value ($standalone.Substring($root.Length+1)) -Encoding ASCII
} finally { Pop-Location }
