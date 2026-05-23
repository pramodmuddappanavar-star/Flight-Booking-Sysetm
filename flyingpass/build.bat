@echo off
gcc server.c -lws2_32 -o flyingpass.exe
if %errorlevel% neq 0 exit /b %errorlevel%
echo Built flyingpass.exe
