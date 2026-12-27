$ErrorActionPreference='Stop'
$vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) {throw 'MSVC missing'}
$vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$build=New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('zft-start-'+[guid]::NewGuid().ToString('N')))
Push-Location $build
try {
    & cmd.exe /d /c "call ""$vc"" >nul && cl /nologo /EHsc /std:c++17 /W4 /Fe:test.exe ""$PSScriptRoot\test.cpp"" ws2_32.lib && test.exe"
    if($LASTEXITCODE){throw 'test failed'}
} finally { Pop-Location }
