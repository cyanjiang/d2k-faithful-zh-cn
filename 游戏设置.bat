@echo off
chcp 65001 >nul
cd /d "%~dp0"
rem Prefer the native Windows settings window; fall back to the in-game wizard.
if exist "游戏设置.exe" (
    start "" "游戏设置.exe"
) else if exist "d2k-settings.exe" (
    start "" "d2k-settings.exe"
) else if exist "d2k.exe" (
    start "" "d2k.exe" --display-setup
) else if exist "bin\d2k.exe" (
    start "" "bin\d2k.exe" --display-setup
) else (
    echo 找不到设置程序，请把本文件放在游戏可执行文件所在目录。
    pause
)
