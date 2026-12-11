@echo off
REM Formula Zero-C Trusting-Trust Bootstrap — Windows x86-64 PE32+ wrapper
REM Usage: bootstrap\windows\bootstrap.cmd [-Test] [-Quiet] [out_dir]
powershell -ExecutionPolicy Bypass -File "%~dp0bootstrap.ps1" %*
exit /b %ERRORLEVEL%
