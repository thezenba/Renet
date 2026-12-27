@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"

if not exist build\purrnet mkdir build\purrnet
if not exist build\renet mkdir build\renet

echo [1/3] Compilando camada nativa PurrNet Cheetah (C17 x86)...
cl /nologo /utf-8 /std:c17 /O2 /MT /W3 /c /Fo:build\purrnet\ ^
  /FI"renet_msvc_c17.h" ^
  /I"src" ^
  /I"third_party\purrnet" ^
  /I"third_party\purrnet\renet_include" ^
  /I"third_party\purrnet\engine\include" ^
  /I"third_party\purrnet\platform\include" ^
  /I"third_party\purrnet\platform\src" ^
  third_party\purrnet\renet_purr_shim.c ^
  third_party\purrnet\renet_purr_bridge.c ^
  third_party\purrnet\engine\src\sha256.c ^
  third_party\purrnet\engine\src\time.c ^
  third_party\purrnet\platform\src\rooms.c ^
  third_party\purrnet\platform\src\purrlay.c ^
  third_party\purrnet\platform\src\udp.c ^
  third_party\purrnet\platform\src\arrivals.c ^
  third_party\purrnet\platform\src\fetch.c ^
  third_party\purrnet\platform\src\http.c ^
  third_party\purrnet\platform\src\rtc\aes.c ^
  third_party\purrnet\platform\src\rtc\cert.c ^
  third_party\purrnet\platform\src\rtc\crypto.c ^
  third_party\purrnet\platform\src\rtc\dtls.c ^
  third_party\purrnet\platform\src\rtc\ice.c ^
  third_party\purrnet\platform\src\rtc\json.c ^
  third_party\purrnet\platform\src\rtc\net.c ^
  third_party\purrnet\platform\src\rtc\p256.c ^
  third_party\purrnet\platform\src\rtc\peer.c ^
  third_party\purrnet\platform\src\rtc\pinned.c ^
  third_party\purrnet\platform\src\rtc\rsa.c ^
  third_party\purrnet\platform\src\rtc\sctp.c ^
  third_party\purrnet\platform\src\rtc\sdp.c ^
  third_party\purrnet\platform\src\rtc\stun.c ^
  third_party\purrnet\platform\src\rtc\tls.c ^
  third_party\purrnet\platform\src\rtc\ws.c
if errorlevel 1 exit /b 1

echo [2/3] Compilando modulos Renet (C++17 x86)...
cl /nologo /utf-8 /std:c++17 /O2 /MT /EHsc /W3 /c /Fo:build\renet\ ^
  /I"src" ^
  src\renet_log.cpp ^
  src\renet_config.cpp ^
  src\renet_transport.cpp ^
  src\renet_steam.cpp ^
  src\renet_ui.cpp ^
  src\version_proxy.cpp
if errorlevel 1 exit /b 1

echo [3/3] Linkando Renet\version.dll...
link /nologo /DLL /DEF:src\version.def /OUT:version.dll /IMPLIB:build\renet\version.lib ^
  build\purrnet\*.obj ^
  build\renet\*.obj ^
  ws2_32.lib secur32.lib advapi32.lib crypt32.lib ole32.lib gdi32.lib gdiplus.lib opengl32.lib user32.lib shell32.lib
if errorlevel 1 exit /b 1

echo OK: %~dp0version.dll compilado com sucesso!
exit /b 0
