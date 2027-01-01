@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Rustler V11 - Station S3
set "RESULT=1"
pushd "%~dp0" || exit /b 1
set "PY=%LOCALAPPDATA%\Rustler-UARTDiag\py510\Scripts\python.exe"
for %%F in (s3_ffb.py images\S3.bin banc.py installation.py controle_image.py) do if not exist "%%F" goto :extract
if not exist "%PY%" goto :missing
"%PY%" -E -s -B -u -X utf8 "s3_ffb.py"
set "RESULT=%ERRORLEVEL%"
goto :end
:extract
echo Extrais tout le ZIP dans un nouveau dossier avant de lancer ce fichier.
goto :end
:missing
echo Utilise le PC qui a servi a installer G29.cmd. Voir le README.
:end
echo.
pause
popd
exit /b %RESULT%
