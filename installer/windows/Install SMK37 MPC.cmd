@echo off
chcp 65001 >nul
title SMK37 MPC
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-SMK37-MPC.ps1"
if errorlevel 1 pause
