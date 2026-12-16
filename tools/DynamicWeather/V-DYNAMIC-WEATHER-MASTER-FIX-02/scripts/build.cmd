@echo off
setlocal
cd /d "%~dp0.."
set "TEMP=%CD%\tmp"
set "TMP=%TEMP%"
if not exist tmp mkdir tmp
if "%~1"=="" exit /b 2
if exist "build\%~1" exit /b 3
mkdir "build\%~1"
if errorlevel 1 exit /b 4
echo %date% %time% build %~1 Windows x64 VS2022 release sdk26100 >"build\%~1\start.txt"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" 10.0.26100.0
if errorlevel 1 exit /b 5
pushd "build\%~1"
cl /nologo /EHsc /O2 /MT /W4 /std:c++20 /utf-8 /DNOMINMAX /DUNICODE /D_UNICODE /I..\..\src\stand ..\..\src\Weather.cpp ..\..\src\stand\*.cpp /Fe:Weather.exe /link d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib user32.lib gdi32.lib >build.log 2>&1
type build.log
if errorlevel 1 exit /b 6
if not exist Weather.exe exit /b 7
set "SHADER=%~1.hlsl"
if not "%~2"=="" set "SHADER=%~2.hlsl"
copy /b ..\..\src\%SHADER% Weather.hlsl >nul
Weather.exe bake Weather.hlsl >shader.log 2>&1
set "result=%ERRORLEVEL%"
type shader.log
exit /b %result%
