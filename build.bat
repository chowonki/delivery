@echo off
chcp 65001 >nul
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio 2022가 필요해요.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%i"
if not defined MSBUILD (
  echo MSBuild를 찾지 못했어요.
  exit /b 1
)
"%MSBUILD%" "%~dp0DeliveryCheck.vcxproj" /p:Configuration=Release /p:Platform=x64 /m /v:m
if errorlevel 1 exit /b 1
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\pack.ps1"
if errorlevel 1 exit /b 1
