@echo off
rem Sets up the co-producer for the app. Run it once, and again after an update.
cd /d "%~dp0"

py -3.11 -m venv .venv
if errorlevel 1 (
    echo.
    echo Python 3.11 was not found. Install it from https://www.python.org/downloads/ and run this again.
    pause
    exit /b 1
)

.venv\Scripts\python -m pip install -r requirements.txt
if errorlevel 1 (
    echo.
    echo The setup did not finish. Check your internet connection and run this again.
    pause
    exit /b 1
)

echo.
echo The co-producer is ready. You can use it in the app now.
pause
