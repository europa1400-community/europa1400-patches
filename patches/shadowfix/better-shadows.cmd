@echo off
setlocal
set "E1400_BETTER_SHADOWS=1"
set "game_exe=%~f1"
if not "%~1"=="" goto launch
if exist "%~dp0..\Europa1400Gold_TL.exe" set "game_exe=%~dp0..\Europa1400Gold_TL.exe"
if defined game_exe goto launch
if exist "%~dp0..\GildeGold_TL.exe" set "game_exe=%~dp0..\GildeGold_TL.exe"
:launch
if not defined game_exe goto usage
if not exist "%game_exe%" goto usage
"%~dp0e1400patch-launch.exe" "%game_exe%"
exit /b %errorlevel%
:usage
echo Usage: better-shadows.cmd "C:\path\to\Europa1400Gold_TL.exe"
echo This experimental opt-in needs shadowfix and its matching build table installed.
exit /b 1
