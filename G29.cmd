@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Rustler V11 - Installation G29 autonome - Station et voiture, CYD a part
pushd "%~dp0" || exit /b 1
echo Rustler V11   /   G29  -  Station S3  -  D1 mini Pro  /  CYD a part
echo.
for %%F in (banc.py installation.py controle_image.py images\D1.bin images\S3.bin) do if not exist "%%F" goto :incomplet
if not defined LOCALAPPDATA goto :erreur
set "ENV_DIR=%LOCALAPPDATA%\Rustler-UARTDiag\py510"
set "PY=%ENV_DIR%\Scripts\python.exe"
if exist "%PY%" goto :test
echo Premier lancement. Preparation de Python dans un environnement local dedie.
py -3 -I -c "import sys; sys.exit(sys.version_info[:2] < (3,10))" >nul 2>nul
if not errorlevel 1 goto :py
python -I -c "import sys; sys.exit(sys.version_info[:2] < (3,10))" >nul 2>nul
if errorlevel 1 goto :absent
python -I -m venv "%ENV_DIR%"
if errorlevel 1 goto :erreur
goto :test
:py
py -3 -I -m venv "%ENV_DIR%"
if errorlevel 1 goto :erreur
:test
"%PY%" -I -c "import tkinter,sys; sys.exit(sys.version_info[:2] < (3,10))" >nul 2>nul
if errorlevel 1 goto :tk
"%PY%" -I -c "import esptool,serial,sys; sys.exit(esptool.__version__ != '5.1.0' or serial.VERSION != '3.5')" >nul 2>nul
if not errorlevel 1 goto :action
echo Installation locale de esptool 5.1.0 et pyserial 3.5. Internet requis.
"%PY%" -I -m pip --disable-pip-version-check install "esptool==5.1.0" "pyserial==3.5"
if errorlevel 1 goto :erreur
:action
"%PY%" -E -s -B -u "banc.py"
set "RESULTAT=%ERRORLEVEL%"
goto :fin
:incomplet
echo Extrais tout le ZIP avant d'ouvrir ce fichier.
goto :echec
:tk
echo Python 3.10+ avec Tcl/Tk est requis. Verifie ton installation Python.
goto :echec
:absent
echo Python 3.10 ou plus recent introuvable. Essaie depuis le terminal ESP-IDF
echo ou installe Python 3.12 depuis python.org puis relance ce fichier.
goto :echec
:erreur
echo Installation locale impossible. Verifie Python, pip et la connexion Internet.
:echec
set "RESULTAT=1"
:fin
echo.
pause
popd
exit /b %RESULTAT%
