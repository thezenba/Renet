@echo off
setlocal
cd /d "%~dp0"

tasklist /FI "IMAGENAME eq vagante.exe" 2>nul | find /I "vagante.exe" >nul
if not errorlevel 1 (
    echo [ERRO] Feche o Vagante antes de desinstalar o Renet!
    pause
    exit /b 1
)

if exist "..\version.dll" (
    del /F /Q "..\version.dll"
    echo [OK] version.dll removido da pasta do Vagante.
) else (
    echo [INFO] version.dll nao estava instalado.
)

echo [OK] Renet desinstalado. O jogo voltara ao multiplayer original da Steam.
exit /b 0
