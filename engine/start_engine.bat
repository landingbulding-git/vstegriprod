@echo off
title PromptSampler engine
cd /d "%~dp0"
if not exist ".venv\Scripts\python.exe" (
  echo Engine is not set up yet. Run scripts\setup_engine.ps1 first.
  pause
  exit /b 1
)
".venv\Scripts\python.exe" -m promptsampler_engine
pause
