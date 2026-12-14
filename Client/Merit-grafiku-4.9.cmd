@echo off
setlocal
set "TCLIENT_LOOK=full"
if "%~1"=="" goto run
for %%L in (baseline nobloom nosheen terrain filter sky mask full) do (
  if /i "%~1"=="%%L" (
    set "TCLIENT_LOOK=%%L"
    goto run
  )
)
echo Pouziti: %~nx0 [baseline^|nobloom^|nosheen^|terrain^|filter^|sky^|mask^|full]
exit /b 2
:run
echo Varianta %TCLIENT_LOOK%
call "%~dp0Merit-grafiku-4.7.cmd" modern
exit /b %ERRORLEVEL%
