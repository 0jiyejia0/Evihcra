param([ValidateSet('x64','x86','arm64')][string]$Arch='x64', [ValidateSet('Debug','Release')][string]$Config='Release', [switch]$Fresh)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$OutputEncoding=[Console]::OutputEncoding
& chcp.com 65001 | Out-Null
$projectDir=Split-Path -Parent $PSScriptRoot
$vswherePath=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Test-Path -LiteralPath $vswherePath)) { throw 'Visual Studio C++ Build Tools are required.' }
$vsPath=& $vswherePath -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vsPath) { throw 'No Visual Studio C++ installation found.' }
$vcvarsPath=Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsall.bat'
$vcArch=@{x64='x64';x86='x64_x86';arm64='x64_arm64'}[$Arch]
$environmentLines=& cmd.exe /d /s /c "`"$vcvarsPath`" $vcArch >nul && set"
if ($LASTEXITCODE -ne 0) { throw 'vcvars failed.' }
foreach ($envLine in $environmentLines) { if ($envLine -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1],$matches[2],'Process') } }
$env:VSLANG='1033'
$cmakePath=Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninjaPath=Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
$buildDir=Join-Path $projectDir "build\windows-$Arch-$($Config.ToLower())"
$configureArgs=@('-S',$projectDir,'-B',$buildDir,'-G','Ninja',"-DCMAKE_BUILD_TYPE=$Config","-DCMAKE_MAKE_PROGRAM=$ninjaPath")
if ($Fresh) { $configureArgs+='--fresh' }
& $cmakePath @configureArgs
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
& $cmakePath --build $buildDir --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
if ($Arch -ne 'arm64') {
    & (Join-Path (Split-Path $cmakePath) 'ctest.exe') --test-dir $buildDir --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
} else { Write-Output 'ARM64 cross build complete; execution requires an ARM64 device.' }
