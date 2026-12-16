@echo off
setlocal
cd /d "%~dp0.."
set "TEMP=%CD%\tmp"
set "TMP=%TEMP%"
if exist "build\contracts" exit /b 2
mkdir "build\contracts"
echo %date% %time% MSVC x64 Contracts >build\contracts\start.txt
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" 10.0.26100.0
if errorlevel 1 exit /b 1
cd build\contracts
cl /nologo /EHsc /O2 /MT /W4 /std:c++20 /utf-8 /DNOMINMAX ..\..\src\Contracts.cpp >build.log 2>&1
if errorlevel 1 exit /b 1
Contracts.exe >checks.log
if errorlevel 1 exit /b 1
type checks.log
