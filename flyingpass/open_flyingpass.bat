@echo off
cd /d "%~dp0"
tasklist /FI "IMAGENAME eq flyingpass.exe" 2>NUL | find /I "flyingpass.exe" >NUL
if errorlevel 1 (
  if not exist flyingpass.exe call build.bat
  start "FlyingPass Server" /min flyingpass.exe
  timeout /t 2 /nobreak >NUL
)
start "" "http://localhost:8080"
