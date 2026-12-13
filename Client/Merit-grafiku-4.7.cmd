@echo off
setlocal
set "OUT=%~dp0..\.runtime\graphics"
if not exist "%OUT%\" mkdir "%OUT%"
if not exist "%OUT%\" exit /b 1
set "TCLIENT_GRAPHICS=preferred"
if /i "%~1"=="modern" set "TCLIENT_GRAPHICS=modern"
set "TCLIENT_WORLD_AB=0"
set "TCLIENT_BGFX_PROFILE=0"
set "RUN=%OUT%\grafika47-%RANDOM%-%RANDOM%"
if /i "%~1"=="classic" (
  set "TCLIENT_GRAPHICS=classic"
  set "RUN=%OUT%\klasika-%RANDOM%-%RANDOM%"
)
set "TCLIENT_DEVICE_LOG=%RUN%-device.txt"
set "TCLIENT_FRAME_CSV=%RUN%-frames.csv"
set "TCLIENT_FX_LOG=%RUN%-passes.csv"
set "TCLIENT_CRT_TRACE=%RUN%-invalid.bin"
set "TCLIENT_BGFX_LOG=%RUN%-bgfx.txt"
if exist "%TCLIENT_FRAME_CSV%" exit /b 1
if exist "%TCLIENT_FX_LOG%" exit /b 1
if exist "%TCLIENT_CRT_TRACE%" exit /b 1
if not exist "%~dp0..\Game\x64\TClient.exe" goto missing
echo Profil %TCLIENT_GRAPHICS%. Prihlas se, u NPC 10 sekund stuj a otoc kamerou.
echo Vyber postavu, dvakrat otevri a zavri jeji panel.
echo Probehni se, vyzkousej vybavu a pokud muzes, nasedni a sesedni.
echo Po asi minute hru normalne ukonci. Souhrn bude v .runtime\graphics.
pushd "%~dp0..\Game" || goto missing
start "" /wait "%~dp0..\Game\x64\TClient.exe" 127.0.0.1 4816
set "EXITCODE=%ERRORLEVEL%"
popd
echo Exit %EXITCODE% > "%RUN%-exit.txt"
echo Klient skoncil s kodem %EXITCODE%.
set "PYTHONUTF8=1"
chcp 65001 >nul
python "%~dp0grafika.py" "%RUN%"
if exist "%RUN%-frames.csv" if not exist "%RUN%-panel.txt" (
  python "%~dp0panel_report.py" "%RUN%" > "%RUN%-panel.txt"
  type "%RUN%-panel.txt"
)
echo Soubory mereni zacinaji %RUN%
pause
exit /b %EXITCODE%
:missing
echo Chybi klient nebo adresar Game. Spust Client\build.ps1 -Deploy.
pause
exit /b 1
