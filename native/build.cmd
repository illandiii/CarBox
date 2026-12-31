@echo off
rem build.cmd <folder with vise.hpp>  - builds and tests phone-canvas.asi with Visual Studio
setlocal
if "%~1"=="" echo usage: build.cmd ^<VISE include folder^> & exit /b 2
set "vise=%~f1"
set "vs="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%i"
if not defined vs echo Visual Studio with C++ was not found & exit /b 3
call "%vs%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 || exit /b 3
cd /d "%~dp0"
if not exist out mkdir out
set "libs=d2d1.lib dwrite.lib windowscodecs.lib ole32.lib user32.lib d3d12.lib dxgi.lib"
rem Every file once, four at a time. Then the programs are put together from them.
cl.exe /nologo /MP4 /c /std:c++20 /utf-8 /O2 /MT /EHsc /W4 /WX /guard:cf /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"%vise%" /Foout\ src\*.cpp tests\*.cpp ..\tools\preview.cpp || exit /b 4
cd out
set "ld=link.exe /nologo /guard:cf /DYNAMICBASE /NXCOMPAT"
rem The plugin itself does not import Direct3D 12: it uses the one the game has loaded.
%ld% /DLL plugin.obj page.obj paint.obj screen.obj slots.obj d2d1.lib dwrite.lib windowscodecs.lib ole32.lib user32.lib /OUT:phone-canvas.asi || exit /b 4
%ld% page_test.obj page.obj paint.obj %libs% /OUT:page_test.exe || exit /b 4
%ld% screen_test.obj screen.obj slots.obj %libs% /OUT:screen_test.exe || exit /b 4
%ld% plugin_test.obj %libs% /OUT:plugin_test.exe || exit /b 4
%ld% preview.obj page.obj paint.obj %libs% /OUT:preview.exe || exit /b 4
.\page_test.exe || exit /b 5
.\screen_test.exe || exit /b 5
.\plugin_test.exe phone-canvas.asi || exit /b 5
copy /y phone-canvas.asi ..\..\package\carbox\plugins\ >nul || exit /b 6
