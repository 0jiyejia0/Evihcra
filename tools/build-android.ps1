param([ValidateSet('Debug','Release')][string]$Config='Debug', [string]$Task='')
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$OutputEncoding=[Console]::OutputEncoding
$root=Split-Path -Parent $PSScriptRoot
$sdk=if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA 'Android/Sdk' }
$env:ANDROID_HOME=$sdk
$env:JAVA_HOME=Join-Path $env:ProgramFiles 'Android/Android Studio/jbr'
$gradle=Get-Command gradle -ErrorAction SilentlyContinue
if (!$gradle) {
    $gradle=Get-ChildItem -LiteralPath (Join-Path $HOME '.gradle/wrapper/dists/gradle-8.13-bin') -Filter gradle.bat -Recurse | Select-Object -ExpandProperty FullName
} else { $gradle=$gradle.Source }
if (!$gradle) { throw 'Gradle 8.13 is required (or use Android Studio).' }
if (!$Task) { $Task="assemble$Config" }
& $gradle -p (Join-Path $root 'platforms/android') $Task --no-daemon
if ($LASTEXITCODE -ne 0) { throw 'Android build failed.' }
