@echo off
rem The Super3DX+ server: its window open while it runs (Ctrl+C or closing it stops it). config.json is made on the first start.
cd /d "%~dp0"
where py >nul 2>nul && (py -3 s3dx_server.py %*) || (python s3dx_server.py %*)
pause
