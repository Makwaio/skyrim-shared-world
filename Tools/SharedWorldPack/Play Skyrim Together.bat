@echo off
title Skyrim Together
rem Starts Skyrim Together and gets you in the world by itself. To start over, delete server.txt and password.txt in the install folder.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install\Start.ps1"
