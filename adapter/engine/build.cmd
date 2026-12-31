@echo off
rem build.cmd <folder with vise.hpp> <game exe>  - builds and tests cadillac-engine.asi
setlocal
if "%~2"=="" echo usage: build.cmd ^<VISE include folder^> ^<game_scarlett_master.exe^> & exit /b 2
set "vise=%~f1"
set "game=%~f2"
set "vs="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%i"
if not defined vs echo Visual Studio with C++ was not found & exit /b 3
call "%vs%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 || exit /b 3
cd /d "%~dp0"
if not exist out mkdir out
set "cc=cl.exe /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /W4 /WX /guard:cf /Brepro /DNOMINMAX /DWIN32_LEAN_AND_MEAN"
%cc% /Foout\ voice_test.cpp /link /Brepro /OUT:out\voice_test.exe || exit /b 4
%cc% /Foout\ item_test.cpp /link /Brepro /OUT:out\item_test.exe || exit /b 4
%cc% /Foout\ fees_test.cpp /link /Brepro /OUT:out\fees_test.exe || exit /b 4
%cc% /Foout\ unlock_test.cpp /link /Brepro /OUT:out\unlock_test.exe || exit /b 4
%cc% /Foout\ bundle_test.cpp /link /Brepro /OUT:out\bundle_test.exe || exit /b 4
%cc% /Foout\ saved_test.cpp /link /Brepro /OUT:out\saved_test.exe || exit /b 4
%cc% /Foout\ aero_test.cpp /link /Brepro /OUT:out\aero_test.exe || exit /b 4
%cc% /Foout\ shelf_test.cpp /link /Brepro /OUT:out\shelf_test.exe || exit /b 4
%cc% /Foout\ card_test.cpp /link /Brepro /OUT:out\card_test.exe || exit /b 4
%cc% /LD /I"%vise%" /Foout\ engine.cpp /link /Brepro /guard:cf /DYNAMICBASE /NXCOMPAT psapi.lib /IMPLIB:out\engine.lib /OUT:out\cadillac-engine.asi || exit /b 4
%cc% /I"%vise%" /Foout\ plugin_test.cpp /link /Brepro /OUT:out\plugin_test.exe || exit /b 4
out\voice_test.exe "%game%" || exit /b 5
out\item_test.exe "%game%" || exit /b 5
out\fees_test.exe "%game%" || exit /b 5
out\unlock_test.exe "%game%" || exit /b 5
out\bundle_test.exe "%game%" || exit /b 5
out\saved_test.exe "%game%" || exit /b 5
out\aero_test.exe "%game%" || exit /b 5
out\card_test.exe "%game%" || exit /b 5
out\shelf_test.exe "%game%" || exit /b 5
out\plugin_test.exe "%~dp0out\cadillac-engine.asi" || exit /b 5
