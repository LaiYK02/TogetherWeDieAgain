@echo off
cd /d "%~dp0"
if not exist main.exe (
    echo main.exe not found. Build the project first: Ctrl+Shift+B in VS Code.
    pause
    exit /b 1
)
main.exe --hero wargreymon
