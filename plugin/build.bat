@echo off
rem Builds build\plugin\Reflectron.dll (32-bit) and runs the self-test. Called by build.js.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -products * -latest -property installationPath`) do set "VS=%%i"
if not defined VS echo Visual Studio Build Tools not found & exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0.."
if not exist build\plugin mkdir build\plugin
set FLAGS=/nologo /O2 /MT /W4 /WX /Fobuild\plugin\
cl %FLAGS% /DSELFTEST plugin\racemenu.cpp /Fe:build\plugin\selftest.exe || exit /b 1
build\plugin\selftest.exe || exit /b 1
cl %FLAGS% /LD plugin\racemenu.cpp /Fe:build\plugin\Reflectron.dll || exit /b 1
