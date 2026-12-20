# Copies PromptSampler.vst3 into the system VST3 folder (asks for admin rights).
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\install_plugin.ps1 [path\to\PromptSampler.vst3]
# Without a path it looks in the local build folder and the Downloads folder.
param([string]$Source)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

if (-not $Source) {
    $candidates = @(
        (Join-Path $repo "plugin\build\PromptSampler_artefacts\Release\VST3\PromptSampler.vst3"),
        (Join-Path $env:USERPROFILE "Downloads\PromptSampler-VST3\PromptSampler.vst3"),
        (Join-Path $env:USERPROFILE "Downloads\PromptSampler.vst3")
    )
    $Source = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Source -or -not (Test-Path $Source)) {
    throw "PromptSampler.vst3 not found. Download it from the GitHub Actions run (see README) and pass its path."
}
$Source = (Resolve-Path $Source).Path

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Start-Process powershell -Verb RunAs -ArgumentList "-ExecutionPolicy Bypass -File `"$PSCommandPath`" -Source `"$Source`""
    exit 0
}

$dest = Join-Path $env:CommonProgramFiles "VST3\PromptSampler.vst3"
if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
Copy-Item $Source $dest -Recurse
Write-Host "Installed to $dest. In Studio One: Options > Locations > VST Plug-Ins > Refresh (or restart Studio One)." -ForegroundColor Green
Read-Host "Press Enter to close"
