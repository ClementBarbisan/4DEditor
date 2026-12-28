@echo off
rem Builds bin\Release\4DSpace.exe and platforms\windows-vulkan\player.exe. Usage: build.bat [Debug|Release]
setlocal
set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=Release
set VSWHERE="%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist %VSWHERE% echo Visual Studio with the "Desktop development with C++" workload is required. & exit /b 1
for /f "usebackq delims=" %%i in (`%VSWHERE% -latest -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set MSBUILD="%%i"
if not defined MSBUILD echo MSBuild was not found. & exit /b 1
%MSBUILD% "%~dp04DSpace.vcxproj" /m /nologo /v:minimal /p:Configuration=%CONFIG% /p:Platform=x64
if errorlevel 1 exit /b 1
rem The program that games built for Vulkan consist of.
%MSBUILD% "%~dp0VulkanPlayer.vcxproj" /m /nologo /v:minimal /p:Configuration=%CONFIG% /p:Platform=x64
