@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_requested_cards.ps1" %*
exit /b %ERRORLEVEL%
