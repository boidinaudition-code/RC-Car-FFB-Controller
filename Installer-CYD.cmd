@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Rustler V11 - CYD seul - 180 degres
pushd "%~dp0" || exit /b 1
if not exist "images\dashboard_cyd.bin" goto :incomplet
if not exist "Ecran\cyd_flash.py" goto :incomplet
echo Rustler - Mise a jour de l'ecran seul
echo.
set "PY=%LOCALAPPDATA%\Rustler-UARTDiag\py510\Scripts\python.exe"
if not exist "%PY%" goto :env
"%PY%" -I -c "import esptool,serial,sys;sys.exit(esptool.__version__!='5.1.0')" >nul 2>nul
if not errorlevel 1 goto :run
:env
set "VENV=%LOCALAPPDATA%\Rustler-CYD\py510"
set "PY=%VENV%\Scripts\python.exe"
if exist "%PY%" goto :deps
py -3 -I -c "import sys; sys.exit(sys.version_info[:2] < (3,10))" >nul 2>nul
if not errorlevel 1 goto :launcher
python -I -c "import sys;sys.exit(sys.version_info[:2] < (3,10))" >nul 2>nul
if errorlevel 1 goto :python
python -I -m venv "%VENV%"
if errorlevel 1 goto :erreur
goto :deps
:launcher
py -3 -I -m venv "%VENV%"
if errorlevel 1 goto :erreur
:deps
"%PY%" -I -c "import esptool,serial,sys;sys.exit(esptool.__version__!='5.1.0')" >nul 2>nul
if not errorlevel 1 goto :run
"%PY%" -I -m pip --disable-pip-version-check install "esptool==5.1.0" "pyserial==3.5"
if errorlevel 1 goto :erreur
:run
"%PY%" -I -B -u -X utf8 "Ecran\cyd_flash.py"
set "RV=%ERRORLEVEL%"
goto :fin
:incomplet
echo Extrais tout le ZIP avant d'ouvrir Installer-CYD.cmd.
goto :erreur
:python
echo Python 3.10 ou plus recent est necessaire.
:erreur
set "RV=1"
:fin
popd
echo.
pause
exit /b %RV%
