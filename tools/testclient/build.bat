@echo off
rem Builds tools\testclient\build\test_client.exe (needs Visual Studio 2022 with C++ and asio at C:\asio-1.18.0).
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
	echo Visual Studio with C++ tools not found
	exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%~dp0build" mkdir "%~dp0build"
cd /d "%~dp0build"
cl /nologo /std:c++20 /EHsc /O1 /MT /W3 /I C:\asio-1.18.0\include /I "%~dp0..\..\Server" "%~dp0test_client.cpp" /Fe:test_client.exe
