@echo off
setlocal
set "TCLIENT_LOOK=full"
set "TCLIENT_SHADOW_CHECK=full"
set "TCLIENT_AA_CHECK=profile"
set "TCLIENT_AA_BENCH="
set "TCLIENT_RESIZE_CHECK="
if /i "%~1"=="resize" (
  set "TCLIENT_RESIZE_CHECK=1"
  set "TCLIENT_DRED=1"
  set "TCLIENT_RENDERER=D3D12"
  goto run
)
for %%L in (orbit orbit1080) do if /i "%~1"=="%%L" (
  set "TCLIENT_AA_BENCH=%%L"
  set "TCLIENT_PACING="
  goto run
)
if "%~1"=="" goto run
for %%L in (baseline off fxaa smaa profile) do (
  if /i "%~1"=="%%L" (
    set "TCLIENT_AA_CHECK=%%L"
    goto run
  )
)
echo Pouziti: %~nx0 [baseline^|off^|fxaa^|smaa^|profile^|orbit^|orbit1080^|resize]
exit /b 2
:run
call "%~dp0Merit-grafiku-4.7.cmd" modern
exit /b %ERRORLEVEL%
