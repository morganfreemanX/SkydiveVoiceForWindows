@echo off
setlocal
cd /d "%~dp0"
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
)
if not defined WindowsSDKVersion exit /b 1
set SDK=%WindowsSDKVersion:\=%
powershell.exe -NoProfile -ExecutionPolicy Bypass -File prepare.ps1 %SDK% || exit /b 1
if not exist out mkdir out
set FLAGS=/nologo /std:c++20 /permissive- /EHsc /utf-8 /O2 /MT /W4 /DUNICODE /D_UNICODE /I.work\projection-%SDK% /Foout\
set LIBS=windowsapp.lib d3d11.lib user32.lib gdi32.lib ole32.lib shell32.lib dwmapi.lib winmm.lib comctl32.lib wtsapi32.lib
if /i "%1"=="test" goto tests
rc /nologo /c65001 /fo out\version.res version.rc || exit /b 1
cl %FLAGS% main.cpp out\version.res /Feout\SkydiveVoice.exe /link /MANIFEST:EMBED /SUBSYSTEM:WINDOWS %LIBS% || exit /b 1
if /i not "%1"=="all" exit /b 0
:tests
cl %FLAGS% tests.cpp /Feout\tests.exe /link %LIBS% || exit /b 1
out\tests.exe || exit /b 1
cl %FLAGS% crosscheck.cpp /Feout\crosscheck.exe /link %LIBS% || exit /b 1
out\crosscheck.exe || exit /b 1
if /i "%1"=="all" powershell.exe -NoProfile -ExecutionPolicy Bypass -File package.ps1
exit /b %errorlevel%


