@echo off
setlocal

set "APP_NAME=DirectVideo"
set "EXE_NAME=directvideo.exe"
set "REG_KEY=HKCU\Software\Microsoft\Windows\CurrentVersion\Run"
set "STARTUP_APPROVED_KEY=HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run"
set "DATA_DIR=%LOCALAPPDATA%\DirectVideo"
set "SCRIPT_DIR=%~dp0"

echo [1/4] Menghentikan proses %EXE_NAME% jika sedang berjalan...
taskkill /IM "%EXE_NAME%" /F >nul 2>nul

echo [2/4] Menghapus entri auto-start dari Registry...
if exist "%SCRIPT_DIR%%EXE_NAME%" (
    "%SCRIPT_DIR%%EXE_NAME%" --uninstall >nul 2>nul
)
reg delete "%REG_KEY%" /v "%APP_NAME%" /f >nul 2>nul
reg delete "%STARTUP_APPROVED_KEY%" /v "%APP_NAME%" /f >nul 2>nul

echo [3/4] Menghapus data sesi dan file sementara...
if exist "%DATA_DIR%" (
    rmdir /s /q "%DATA_DIR%" >nul 2>nul
)
del /f /q "%TEMP%\wdv_playback_*.mp4" >nul 2>nul

echo [4/4] Menghapus file %EXE_NAME%...
if exist "%SCRIPT_DIR%%EXE_NAME%" (
    del /f /q "%SCRIPT_DIR%%EXE_NAME%" >nul 2>nul
)

echo.
echo [OK] %APP_NAME% berhasil dihapus sampai bersih.
pause
endlocal
