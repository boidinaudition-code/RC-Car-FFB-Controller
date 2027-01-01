@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Rustler V11 - FFB - Enregistrement 5 minutes
pushd "%~dp0" || exit /b 1
set "RESULT=1"
set "PY=%LOCALAPPDATA%\Rustler-UARTDiag\py510\Scripts\python.exe"
if not exist "enregistrer.py" (
  echo Extrais tout le ZIP avant de lancer ce fichier.
  goto :fin
)
if not exist "%PY%" (
  echo Utilise le PC qui a servi a installer G29.cmd. Voir le README.
  goto :fin
)
"%PY%" -I -B -u -X utf8 "enregistrer.py"
set "RESULT=%ERRORLEVEL%"
:fin
echo.
pause
popd
exit /b %RESULT%
