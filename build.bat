@echo off
setlocal enabledelayedexpansion

REM WatchDogVideo MSVC Build Script (x64 static CRT, /W3)
REM Run from "x64 Native Tools Command Prompt for VS"

where cl >nul 2>nul
if errorlevel 1 (
    echo [ERROR] MSVC compiler 'cl' not found.
    echo Please run this script from "x64 Native Tools Command Prompt for VS".
    exit /b 1
)

where rc >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Resource compiler 'rc' not found.
    exit /b 1
)

echo [1/3] Compiling resources...
rc /nologo /i res /fo res\app.res res\app.rc
if errorlevel 1 exit /b 1

echo [2/3] Compiling C sources...
cl /nologo /W3 /O2 /MT /std:c11 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /Isrc /c src\main.c src\player.c src\hooks.c
if errorlevel 1 exit /b 1

echo [3/3] Linking WatchDogVideo.exe...
link /nologo /SUBSYSTEM:WINDOWS /MANIFEST:NO /OPT:REF /OPT:ICF /OUT:WatchDogVideo.exe main.obj player.obj hooks.obj res\app.res mfplat.lib mf.lib mfuuid.lib shlwapi.lib user32.lib gdi32.lib ole32.lib oleaut32.lib advapi32.lib uuid.lib
if errorlevel 1 exit /b 1

del /q main.obj player.obj hooks.obj res\app.res 2>nul
echo [OK] Build succeeded: WatchDogVideo.exe
endlocal
