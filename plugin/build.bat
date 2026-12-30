@echo off
rem Runs the self-test and builds the 32-bit plugin and shader with the SDK selected by Visual Studio.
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
fxc.exe /nologo /T ps_2_0 /Fo build\ISTV.pso shaders\ISTV.hlsl || exit /b 1
