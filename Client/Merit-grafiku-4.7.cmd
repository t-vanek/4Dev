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
if defined TCLIENT_LOOK set "RUN=%OUT%\grafika49-%RANDOM%-%RANDOM%"
if defined TCLIENT_SHADOW_CHECK (
  set "TCLIENT_WORLD_AB="
  set "RUN=%OUT%\grafika410-%RANDOM%-%RANDOM%"
)
if defined TCLIENT_AA_CHECK (
  set "TCLIENT_WORLD_AB="
  set "RUN=%OUT%\grafika411-%RANDOM%-%RANDOM%"
)
if defined TCLIENT_AA_CHECK set "TCLIENT_LOD_LOG=%RUN%-lod.csv"
if defined TCLIENT_ACTOR_CHECK (
  set "TCLIENT_LOD_LOG="
  set "RUN=%OUT%\grafika412-%RANDOM%-%RANDOM%"
)
if defined TCLIENT_RESIZE_CHECK (
  set "TCLIENT_LOD_LOG="
  set "RUN=%OUT%\resize4111-%RANDOM%-%RANDOM%"
)
if defined TCLIENT_AA_BENCH (
  set "TCLIENT_LOD_LOG="
  set "RUN=%OUT%\aa411-%RANDOM%-%RANDOM%"
)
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
if defined TCLIENT_RESIZE_CHECK (
  echo Grafika 4.11.1, test zmeny rozliseni z 3440x1440 na 1920x1080 a zpet.
  echo Prihlas se na bezpecnem miste a nech hru asi 25 sekund v popredi.
) else if defined TCLIENT_AA_BENCH (
  echo Grafika 4.11, 6 automatickych pruchodu FXAA a SMAA.
  echo Ultra, expozice 100, limit 144. Nehybej postavou ani kamerou.
  echo Nech hru v popredi, dokud se kamera nezastavi, asi 7 minut.
) else if defined TCLIENT_ACTOR_CHECK (
  echo Grafika 4.12, postavy a stiny %TCLIENT_ACTOR_CHECK%.
  if /i "%TCLIENT_ACTOR_CHECK%"=="compare" echo Venku pribliz kameru a pockej 12 sekund na dva zabery v Game\Img.
) else if defined TCLIENT_AA_CHECK (
  echo Grafika 4.11, vyhlazovani %TCLIENT_AA_CHECK%. Volba profile pouziva nastaveni hry.
  echo Sleduj hrany strech, ploty a listi. Pomalu priblizuj a oddaluj kameru u postav.
) else if defined TCLIENT_SHADOW_CHECK (
  echo Grafika 4.10, stiny %TCLIENT_SHADOW_CHECK%. Otoc kamerou kolem stromu, sleduj jeho stin na zemi.
  echo Porovnej postavu ve stinu a na slunci. Mer alespon 60 sekund v popredi.
) else if defined TCLIENT_LOOK (
  echo Grafika 4.9. U portalu, na louce a u reky porovnej stejne uhly kamery.
  echo Nech hru v popredi, po zahrati mer alespon 60 sekund bez zmeny profilu.
) else (
  echo Profil %TCLIENT_GRAPHICS%. Prihlas se, u NPC 10 sekund stuj a otoc kamerou.
  echo Vyber postavu, dvakrat otevri a zavri jeji panel.
  echo Probehni se, vyzkousej vybavu a pokud muzes, nasedni a sesedni.
)
if not defined TCLIENT_AA_BENCH echo Po asi minute hru normalne ukonci. Souhrn bude v .runtime\graphics.
pushd "%~dp0..\Game" || goto missing
start "" /wait "%~dp0..\Game\x64\TClient.exe" 127.0.0.1 4816
set "EXITCODE=%ERRORLEVEL%"
popd
echo Exit %EXITCODE% > "%RUN%-exit.txt"
echo Klient skoncil s kodem %EXITCODE%.
set "PYTHONUTF8=1"
chcp 65001 >nul
python "%~dp0grafika.py" "%RUN%"
if defined TCLIENT_AA_BENCH python "%~dp0aa_report.py" "%RUN%"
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
