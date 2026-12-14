@echo off
setlocal
set "TCLIENT_LOOK=full"
set "TCLIENT_SHADOW_CHECK=full"
set "TCLIENT_AA_CHECK=profile"
set "TCLIENT_AA_BENCH="
set "TCLIENT_RESIZE_CHECK="
set "TCLIENT_ACTOR_CHECK=full"
set "TCLIENT_RENDERER=D3D12"
if "%~1"=="" goto run
for %%L in (baseline light shadows full compare) do if /i "%~1"=="%%L" (
  set "TCLIENT_ACTOR_CHECK=%%L"
  goto run
)
echo Pouziti: %~nx0 [baseline^|light^|shadows^|full^|compare]
exit /b 2
:run
call "%~dp0Merit-grafiku-4.7.cmd" modern
exit /b %ERRORLEVEL%
