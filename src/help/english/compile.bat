@echo off
setlocal
set "HHC=%LOCALAPPDATA%\Programs\HTML Help Workshop\hhc.exe"
if not exist "%HHC%" set "HHC=C:\Program Files (x86)\HTML Help Workshop\hhc.exe"
if not exist "%HHC%" (echo HTML Help Workshop not found& exit /b 2)
if not exist "..\..\..\build\Release_x64\help\english" mkdir "..\..\..\build\Release_x64\help\english"
rem hhc returns 1 on success and 0 on failure, so check the output file instead
if exist "..\..\..\build\Release_x64\help\english\gdrive.chm" del "..\..\..\build\Release_x64\help\english\gdrive.chm"
"%HHC%" gdrive.hhp
if exist "..\..\..\build\Release_x64\help\english\gdrive.chm" (exit /b 0) else (exit /b 1)
