@echo off
setlocal
set "here=%~dp0"
if not exist "%~f1\verified_assets.h" exit /b 2
set "candidate=%~f1"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 3
pushd "%candidate%"
if errorlevel 1 exit /b 4
cl.exe /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /W4 /WX /guard:cf /I. /DCADILLAC_CHECK "%here%entry.cpp" /Fo:verify.obj /Fe:verify.exe /link /DYNAMICBASE /NXCOMPAT
if errorlevel 1 exit /b 5
cl.exe /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /W4 /WX /wd4191 /guard:cf /I. /LD "%here%entry.cpp" /Fo:cadillac.obj /Fe:mod.dll /link /DYNAMICBASE /NXCOMPAT
if errorlevel 1 exit /b 6
popd
