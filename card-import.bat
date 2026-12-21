@echo off
rem Double-click this to bring your YACardEmu cards (the arcade's 3DX+ card files) into a Super3DX+ save: tools\cardimport.py
cd /d "%~dp0"
set "PY="
python --version >nul 2>nul && set "PY=python"
if not defined PY py -3 --version >nul 2>nul && set "PY=py -3"
if not defined PY if exist "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" set "PY=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
if not defined PY (
  echo Python is not installed. Run setup.bat first: it installs it.
  pause
  exit /b 1
)
%PY% tools\cardimport.py %*
if errorlevel 1 pause
