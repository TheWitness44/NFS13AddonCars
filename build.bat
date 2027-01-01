@echo off
rem Builds build\NFS13AddonCars.asi (the plugin) and build\NFS13AddonCars.exe (the command line tool), 32-bit.
rem You need Visual Studio 2022 or its Build Tools, with "Desktop development with C++".
setlocal
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS echo Visual Studio with the C++ tools was not found & exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
cd /d "%~dp0"
if not exist build\asi mkdir build\asi
if not exist build\exe mkdir build\exe
set CXXFLAGS=/nologo /std:c++17 /O2 /EHsc /MT /W3 /MP /utf-8 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /D_SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
set SOURCES=src\common.cpp src\bundle.cpp src\genesys.cpp src\langtable.cpp src\logo.cpp src\memory.cpp src\convert.cpp src\convertedcar.cpp src\stats.cpp src\loader.cpp src\redirect.cpp src\induction.cpp src\paintpacks.cpp src\custmenu.cpp src\modmenu.cpp src\worldspots.cpp src\spotlist.cpp src\spotkey.cpp src\audio.cpp src\enginesound.cpp src\inductionsound.cpp src\carmesh.cpp src\sculpt.cpp src\rims.cpp src\soundlist.cpp src\sliderrow.cpp src\callouts.cpp src\dropin.cpp src\lzma.cpp
cl /nologo /O2 /MT /W1 /c src\third_party\miniz\miniz.c /Fobuild\miniz.obj || exit /b 1
cl %CXXFLAGS% /LD %SOURCES% src\customize.cpp src\lobby.cpp src\carbuild.cpp src\sculptlive.cpp src\stance.cpp src\exhaustnote.cpp src\soundswap.cpp src\setupwindow.cpp src\dllmain.cpp build\miniz.obj /Fobuild\asi\ /Fe:build\NFS13AddonCars.asi /link /NOLOGO || exit /b 1
cl %CXXFLAGS% %SOURCES% src\damage.cpp src\damagewire.cpp src\setupwindow_ui.cpp src\carmaker.cpp src\cli.cpp build\miniz.obj /Fobuild\exe\ /Fe:build\NFS13AddonCars.exe /link /NOLOGO /MANIFEST:EMBED || exit /b 1
echo built build\NFS13AddonCars.asi and build\NFS13AddonCars.exe
