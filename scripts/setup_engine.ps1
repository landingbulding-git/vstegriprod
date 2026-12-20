# Sets up the PromptSampler engine on this computer (run once, on the studio PC).
# Usage (in PowerShell, from the repo folder):
#   powershell -ExecutionPolicy Bypass -File scripts\setup_engine.ps1
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$engine = Join-Path $repo "engine"
$venvPython = Join-Path $engine ".venv\Scripts\python.exe"

function Step($text) { Write-Host "`n=== $text ===" -ForegroundColor Cyan }

# 1. Python 3.10 (stable-audio-tools only supports 3.10)
Step "Checking for Python 3.10"
$hasPy310 = $false
try { & py -3.10 --version | Out-Null; $hasPy310 = ($LASTEXITCODE -eq 0) } catch {}
if (-not $hasPy310) {
    Write-Host "Installing Python 3.10 with winget..."
    winget install --id Python.Python.3.10 -e --accept-source-agreements
    Write-Host "Python installed. Close this window, open a new PowerShell and run this script again." -ForegroundColor Yellow
    exit 0
}

# 2. Virtual environment
if (-not (Test-Path $venvPython)) {
    Step "Creating virtual environment"
    & py -3.10 -m venv (Join-Path $engine ".venv")
}
& $venvPython -m pip install --upgrade pip

# 3. PyTorch with CUDA 12.6 (supports GTX 10xx/16xx and newer NVIDIA cards)
Step "Installing PyTorch (large download, a few minutes)"
& $venvPython -m pip install torch==2.7.1 torchaudio==2.7.1 --index-url https://download.pytorch.org/whl/cu126
if ($LASTEXITCODE -ne 0) { throw "PyTorch install failed" }

# 4. Stable Audio tools + engine requirements
Step "Installing stable-audio-tools and engine requirements"
& $venvPython -m pip install "git+https://github.com/Stability-AI/stable-audio-tools.git"
if ($LASTEXITCODE -ne 0) { throw "stable-audio-tools install failed (is git installed?)" }
& $venvPython -m pip install -r (Join-Path $engine "requirements.txt")
if ($LASTEXITCODE -ne 0) { throw "requirements install failed" }

# 5. Keys
$envFile = Join-Path $engine ".env"
if (-not (Test-Path $envFile)) {
    Step "API keys"
    Copy-Item (Join-Path $engine ".env.example") $envFile
    Write-Host "Paste your keys when asked (they are saved only in engine\.env on this computer)."
    $anthropic = Read-Host "Claude API key (from console.anthropic.com)"
    $hf = Read-Host "Hugging Face token (from huggingface.co/settings/tokens, 'Read' access)"
    (Get-Content $envFile) `
        -replace '^ANTHROPIC_API_KEY=.*', "ANTHROPIC_API_KEY=$anthropic" `
        -replace '^HF_TOKEN=.*', "HF_TOKEN=$hf" | Set-Content $envFile -Encoding utf8
}

# 6. Tell the plugin where the engine lives
$appDir = Join-Path $env:APPDATA "PromptSampler"
New-Item -ItemType Directory -Force $appDir | Out-Null
Set-Content (Join-Path $appDir "engine_path.txt") (Join-Path $engine "start_engine.bat") -Encoding ascii

# 7. Optional: start the engine automatically with Windows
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

# 8. Check the GPU
Step "Checking the GPU"
& $venvPython -c "import torch; ok=torch.cuda.is_available(); print('CUDA available:', ok); print('GPU:', torch.cuda.get_device_name(0) if ok else 'none (will run on CPU, slow)')"

Write-Host "`nDone. Start the engine with engine\start_engine.bat (the first start downloads the model, about 1-2 GB)." -ForegroundColor Green
