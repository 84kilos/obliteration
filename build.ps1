[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$MinHookRoot,
    [string]$CompilerRoot,
    [string]$CSharpCompiler = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe",
    [string]$IconPath
)

$ErrorActionPreference = 'Stop'

function Invoke-Compiler {
    param([string]$Executable, [string[]]$Arguments)
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Executable failed with exit code $LASTEXITCODE"
    }
}

$minHook = (Resolve-Path -LiteralPath $MinHookRoot).Path
if ($CompilerRoot) {
    $gcc = (Get-Item -LiteralPath (Join-Path $CompilerRoot 'gcc.exe')).FullName
    $gxx = (Get-Item -LiteralPath (Join-Path $CompilerRoot 'g++.exe')).FullName
} else {
    $gcc = (Get-Command gcc.exe -CommandType Application).Source
    $gxx = (Get-Command g++.exe -CommandType Application).Source
}
$csc = (Get-Item -LiteralPath $CSharpCompiler).FullName
$config = Join-Path $PSScriptRoot 'config/Obliteration.ini'
$native = Join-Path $PSScriptRoot 'src/native'
$launcher = Join-Path $PSScriptRoot 'src/launcher/steam_bridge.cpp'
$setup = Join-Path $PSScriptRoot 'src/setup'
$output = Join-Path $PSScriptRoot 'build'
$objects = Join-Path $output 'obj'
New-Item -ItemType Directory -Path $objects -Force | Out-Null

$minHookObjects = foreach ($source in 'buffer.c', 'hook.c', 'trampoline.c', 'hde/hde64.c') {
    $file = Join-Path $minHook "src/$source"
    $object = Join-Path $objects ([IO.Path]::GetFileNameWithoutExtension($source) + '.o')
    Invoke-Compiler $gcc @('-O2', '-Wall', '-c', $file, '-o', $object)
    $object
}

$combatSources = foreach ($name in 'combat_tempo.cpp', 'finisher.cpp', 'wounds.cpp',
    'wounded_behavior.cpp', 'ot_camera.cpp', 'ot_audio.cpp', 'ng2_blood.cpp', 'cap_gpu_trace.cpp') {
    Join-Path $native $name
}
$pluginArgs = @('-std=c++17', '-DSIGMA_CAP_GPU_TRACE', '-O2', '-Wall', '-Wextra',
    '-shared', '-static', '-static-libgcc', '-static-libstdc++', '-Wl,--no-insert-timestamp',
    "-I$(Join-Path $minHook 'include')") + $combatSources + $minHookObjects + @(
    '-lole32', '-o', (Join-Path $output 'Obliteration.dll'))
Invoke-Compiler $gxx $pluginArgs

Invoke-Compiler $gxx @('-std=c++17', '-O2', '-Wall', '-Wextra', '-mwindows',
    '-municode', '-static', '-static-libgcc', '-static-libstdc++', '-Wl,--no-insert-timestamp', $launcher,
    '-lshell32', '-lbcrypt', '-o', (Join-Path $output 'ObliterationSteam.exe'))

$setupArgs = @('/nologo', '/target:winexe', '/platform:x64', '/optimize+',
    '/codepage:65001', '/reference:System.Windows.Forms.dll', '/reference:System.Drawing.dll')
if ($IconPath) {
    $setupArgs += '/win32icon:' + (Resolve-Path -LiteralPath $IconPath).Path
}
$setupSources = @((Join-Path $setup 'Program.cs'), (Join-Path $setup 'SteamOptions.cs'))
Invoke-Compiler $csc ($setupArgs + ('/out:' + (Join-Path $output 'OTInstaller.exe')) + $setupSources)
Invoke-Compiler $csc ($setupArgs + @('/define:UNINSTALL', ('/out:' + (Join-Path $output 'OTUninstaller.exe'))) + $setupSources)

Copy-Item -LiteralPath $config -Destination $output -Force
Write-Host 'Built Obliteration.dll, ObliterationSteam.exe, OTInstaller.exe, and OTUninstaller.exe in build.'
