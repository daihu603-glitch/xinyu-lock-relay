@echo off
if exist "C:\Espressif\tools\python\pythonw.exe" (
    start "" "C:\Espressif\tools\python\pythonw.exe" "%~dp0lock_console.pyw"
    exit /b
)
python "%~dp0lock_console.pyw"
if errorlevel 1 pause
