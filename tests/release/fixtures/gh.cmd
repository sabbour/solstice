@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0gh-fixture.ps1" %*
