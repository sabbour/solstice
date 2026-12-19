@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0git-fixture.ps1" %*
