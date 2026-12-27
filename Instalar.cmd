@echo off
setlocal
cd /d "%~dp0"

tasklist /FI "IMAGENAME eq vagante.exe" 2>nul | find /I "vagante.exe" >nul
if not errorlevel 1 (
    echo [ERRO] Feche o Vagante antes de instalar o Renet!
    pause
    exit /b 1
)

if not exist "version.dll" (
    echo [ERRO] version.dll nao encontrado em Renet\. Execute compile.cmd primeiro.
    pause
    exit /b 1
)

if not exist "..\vagante.exe" (
    echo [ERRO] Pasta Renet deve ficar dentro da pasta do Vagante, ao lado de vagante.exe.
    pause
    exit /b 1
)

copy /Y "version.dll" "..\version.dll" >nul
if errorlevel 1 (
    echo [ERRO] Falha ao copiar version.dll para a pasta do jogo.
    pause
    exit /b 1
)

if not exist "renet.ini" (
    echo [renet]> renet.ini
    echo mode=hybrid>> renet.ini
    echo udp_port=7777>> renet.ini
    echo discovery_port=47777>> renet.ini
    echo relay_url=https://purrtransport.purrservers.com>> renet.ini
    echo pass_through_steam=1>> renet.ini
    echo show_hud=1>> renet.ini
)

echo [OK] Mod Renet (PurrNet) instalado em "%~dp0..\"!
echo      Abra o Vagante normalmente e pressione F9 para abrir o painel Renet.
echo      Compativel com VaganteContinue.dll e NGPlusTrainer (dinput8.dll).
exit /b 0
