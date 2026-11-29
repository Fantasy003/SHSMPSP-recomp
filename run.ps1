param([switch]$Diagnostic,[switch]$Instrumented,[string]$SaveDirectory)
$ErrorActionPreference = 'Stop'
$projectDir = $PSScriptRoot
$dataDir = if ($SaveDirectory) { (Resolve-Path -LiteralPath $SaveDirectory).Path } else { "$projectDir/build/shattered" }
$manifest = Get-Content -LiteralPath "$projectDir/build/shattered/manifest.json" -Raw | ConvertFrom-Json
$launchEnvironment = @{
    PSP_DISC_ROOT = "$projectDir/Silent Hill - Shattered Memories (USA)"
    SR_FSDIR = "$dataDir/saves"
    SR_MEMSTICK = "$dataDir/memstick"
    SR_GPU_GE = '1'
    SH_HD_CATALOG = $null
    SH_HD_TEXTURES = $null
    SH_HD_RESTORED = $null
    SH_HD_MOVIES = $null
    SR_NOINPUT = '1'
    SH_FRAMELOG = "$projectDir/build/shattered/run-frames.csv"
    SR_PERMISSIVE = $null
    SR_DISPATCH_PERMISSIVE = $null
}
if ($Diagnostic) { $launchEnvironment.SR_SYSLOG = '1'; $launchEnvironment.SR_IOLOG = '1'; $launchEnvironment.SR_DLGLOG = '1'; $launchEnvironment.SR_AUDIOLOG = '1' }
$previousEnvironment = @{}
foreach ($variableName in $launchEnvironment.Keys) {
    $previousEnvironment[$variableName] = [Environment]::GetEnvironmentVariable($variableName, 'Process')
    [Environment]::SetEnvironmentVariable($variableName, $launchEnvironment[$variableName], 'Process')
}
Push-Location "$projectDir/build/shattered"
try {
    $executable = if ($Instrumented) { './shattered-debug.exe' } else { './shattered.exe' }
    if (Test-Path -LiteralPath './runtime.log') { Copy-Item -LiteralPath './runtime.log' -Destination './runtime-previous.log' -Force }
    'Running' | Set-Content -LiteralPath './runtime-exit.txt'
    $nativeArguments = @('--image','./shattered_image.bin',$manifest.base,$manifest.entry,'./boot.init','none','--gui')
    $nativeProcess = Start-Process -FilePath (Join-Path (Get-Location) $executable) -ArgumentList $nativeArguments `
        -WorkingDirectory (Get-Location).Path -WindowStyle Hidden -Wait -PassThru `
        -RedirectStandardOutput './runtime-out.log' -RedirectStandardError './runtime.log'
    "Exit code: $($nativeProcess.ExitCode)" | Set-Content -LiteralPath './runtime-exit.txt'
    if ($nativeProcess.ExitCode -ne 0) { throw "Game stopped with exit code $($nativeProcess.ExitCode). Details: $projectDir/build/shattered/runtime.log" }
} finally {
    Pop-Location
    foreach ($variableName in $previousEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($variableName, $previousEnvironment[$variableName], 'Process')
    }
}
