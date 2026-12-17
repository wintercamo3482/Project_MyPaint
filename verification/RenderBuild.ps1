param([string]$OutputDir='.work/round2/C', [string]$SourceDir, [switch]$Diagnostics, [switch]$Control)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$build=(New-Item -ItemType Directory -Force $OutputDir).FullName
$vsWhere=Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsRoot=& $vsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATLMFC -property installationPath
Import-Module (Join-Path $vsRoot 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsRoot -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
if($SourceDir){$source=(Resolve-Path $SourceDir).Path}
Push-Location $build
try {
    if($Diagnostics){
        Push-Location $source
        try { & rc.exe /nologo /l 0x412 "/fo$build/MyPaint.res" MyPaint.rc }finally{Pop-Location}
        if($LASTEXITCODE){exit $LASTEXITCODE}
        $sources=@((Join-Path $project 'verification/RenderDiagnostics.cpp'),(Join-Path $source 'MyPaintDlg.cpp'))
        $sources+=@(Get-ChildItem (Join-Path $source 'Paint*.cpp') -File | ForEach-Object FullName)
        & cl.exe /nologo /std:c++14 /EHsc /MT /O2 /utf-8 /DNDEBUG /D_UNICODE /DUNICODE /DMYPAINT_PAINT_DIAGNOSTICS /MP "/I$source" $sources MyPaint.res /Fe:RenderDiagnostics.exe /link /subsystem:console
    }elseif($Control){
        & cl.exe /nologo /std:c++14 /EHsc /MT /O2 /utf-8 /D_UNICODE /DUNICODE (Join-Path $PSScriptRoot 'RenderControl.cpp') /Fe:RenderControl.exe /link /subsystem:windows gdi32.lib user32.lib
    }else{
        & cl.exe /nologo /std:c++14 /EHsc /MT /O2 /utf-8 /LD (Join-Path $PSScriptRoot 'RenderCapture.cpp') /Fe:RenderCapture.dll /link user32.lib
    }
    exit $LASTEXITCODE
}finally{Pop-Location}
