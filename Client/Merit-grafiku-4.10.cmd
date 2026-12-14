@echo off
setlocal
set "TCLIENT_LOOK=full"
set "TCLIENT_SHADOW_CHECK=full"
if "%~1"=="" goto run
for %%L in (baseline selection full nocontact noactorao) do (
  if /i "%~1"=="%%L" (
    set "TCLIENT_SHADOW_CHECK=%%L"
    goto run
  )
)
echo Pouziti: %~nx0 [baseline^|selection^|full^|nocontact^|noactorao]
exit /b 2
:run
call "%~dp0Merit-grafiku-4.7.cmd" modern
exit /b %ERRORLEVEL%
