#Requires -Version 5.1
param(
    [ValidateSet('auto', 'mingw', 'msvc')]
    [string]$Compiler = 'auto'
)

$ErrorActionPreference = 'Stop'

$toolNames = switch ($Compiler) {
    'mingw' { 'g++.exe' }
    'msvc' { 'cl.exe' }
    default { 'g++.exe', 'cl.exe' }
}
$tool = Get-Command -Name $toolNames -CommandType Application -ErrorAction SilentlyContinue |
    Select-Object -First 1
if (-not $tool) {
    throw 'No C++ compiler on PATH. Use MinGW-w64 or open an MSVC Developer PowerShell.'
}

$buildDirectory = Join-Path $PSScriptRoot 'build'
$sources = @('main.cpp', 'platform.cpp', 'renderer.cpp', 'game.cpp') | ForEach-Object {
    Join-Path (Join-Path $PSScriptRoot 'src') $_
}
New-Item -ItemType Directory -Path $buildDirectory -Force | Out-Null

Push-Location -LiteralPath $buildDirectory
try {
    if ($tool.Name -eq 'g++.exe') {
        & $tool.Source -std=c++17 -O2 -Wall -Wextra -static @sources `
            -o ReflectionArena.exe -lopengl32 -lgdi32 -luser32
    } else {
        & $tool.Source /nologo /std:c++17 /EHsc /utf-8 /W4 /O2 /MT /Fe:ReflectionArena.exe @sources `
            /link opengl32.lib gdi32.lib user32.lib
    }
    $buildExitCode = $LASTEXITCODE
} finally {
    Pop-Location
}

if ($buildExitCode -ne 0) {
    exit $buildExitCode
}

Write-Host ('Built ' + (Join-Path $buildDirectory 'ReflectionArena.exe'))
