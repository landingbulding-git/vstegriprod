# Builds the plugin locally. Needs Visual Studio 2022 (Desktop development with C++) and CMake.
# Not needed if you use the GitHub Actions build (see README).
$ErrorActionPreference = "Stop"
$plugin = Join-Path (Split-Path -Parent $PSScriptRoot) "plugin"
cmake -S $plugin -B (Join-Path $plugin "build") -G "Visual Studio 17 2022" -A x64
cmake --build (Join-Path $plugin "build") --config Release --parallel
Write-Host "Built: plugin\build\PromptSampler_artefacts\Release\VST3\PromptSampler.vst3" -ForegroundColor Green
