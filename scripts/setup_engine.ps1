# Sets up the PromptSampler engine on this computer (run once, on the studio PC).
# Usage (in PowerShell, from the repo folder):
#   powershell -ExecutionPolicy Bypass -File scripts\setup_engine.ps1
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$engine = Join-Path $repo "engine"
$venvPython = Join-Path $engine ".venv\Scripts\python.exe"

function Step($text) { Write-Host "`n=== $text ===" -ForegroundColor Cyan }

# 1. Python 3.10 or newer
Step "Checking for Python"
$hasPython = $false
try {
    & py -3 -c "import sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)" 2>$null
    $hasPython = ($LASTEXITCODE -eq 0)
} catch {}
if (-not $hasPython) {
    Write-Host "Installing Python 3.12 with winget..."
    winget install --id Python.Python.3.12 -e --accept-source-agreements
    Write-Host "Python installed. Close this window, open a new PowerShell and run this script again." -ForegroundColor Yellow
    exit 0
}

# 2. Virtual environment + requirements
if (-not (Test-Path $venvPython)) {
    Step "Creating virtual environment"
    & py -3 -m venv (Join-Path $engine ".venv")
}
Step "Installing engine requirements"
& $venvPython -m pip install --upgrade pip --quiet
& $venvPython -m pip install -r (Join-Path $engine "requirements.txt")
if ($LASTEXITCODE -ne 0) { throw "requirements install failed" }

# 3. Keys
$envFile = Join-Path $engine ".env"
if (-not (Test-Path $envFile)) {
    Step "API keys"
    Copy-Item (Join-Path $engine ".env.example") $envFile
    Write-Host "Paste your keys when asked (they are saved only in engine\.env on this computer)."
    $anthropic = Read-Host "Claude API key (console.anthropic.com > API Keys)"
    $stability = Read-Host "Stability AI API key (platform.stability.ai > API Keys)"
    (Get-Content $envFile) `
        -replace '^ANTHROPIC_API_KEY=.*', "ANTHROPIC_API_KEY=$anthropic" `
        -replace '^STABILITY_API_KEY=.*', "STABILITY_API_KEY=$stability" | Set-Content $envFile -Encoding utf8
}

# 4. Tell the plugin where the engine lives
$appDir = Join-Path $env:APPDATA "PromptSampler"
New-Item -ItemType Directory -Force $appDir | Out-Null
Set-Content (Join-Path $appDir "engine_path.txt") (Join-Path $engine "start_engine.bat") -Encoding ascii

# 5. Optional: start the engine automatically with Windows
$answer = Read-Host "Start the engine automatically when Windows starts? (y/n)"
if ($answer -match '^[yY]') {
    $startup = [Environment]::GetFolderPath("Startup")
    $shell = New-Object -ComObject WScript.Shell
    $link = $shell.CreateShortcut((Join-Path $startup "PromptSampler engine.lnk"))
    $link.TargetPath = Join-Path $engine "start_engine.bat"
    $link.WorkingDirectory = $engine
    $link.WindowStyle = 7   # minimized
    $link.Save()
    Write-Host "Added to Startup."
}

Write-Host "`nDone. Start the engine with engine\start_engine.bat (or the plugin's 'Start engine' button)." -ForegroundColor Green
Write-Host "To change keys later, edit engine\.env in Notepad."
