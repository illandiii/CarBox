@echo off
rem build.cmd <folder with vise.hpp> <folder with the packed liveries of a car>
rem Builds and tests livery-swap.asi with Visual Studio. Build phone-canvas.asi first.
setlocal
if "%~2"=="" echo usage: build.cmd ^<VISE include folder^> ^<folder with liveries^> & exit /b 2
set "vise=%~f1"
set "looks=%~f2"
set "vs="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%i"
if not defined vs echo Visual Studio with C++ was not found & exit /b 3
call "%vs%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 || exit /b 3
cd /d "%~dp0"
if not exist ..\out\livery mkdir ..\out\livery
cl.exe /nologo /MP4 /c /std:c++20 /utf-8 /O2 /MT /EHsc /W4 /WX /guard:cf /Brepro /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"%vise%" /Fo..\out\livery\ card.cpp slots.cpp livery.cpp card_test.cpp livery_test.cpp || exit /b 4
cd ..\out\livery
rem The plugin itself does not import Direct3D 12: it uses the one the game has loaded.
link.exe /nologo /Brepro /guard:cf /DYNAMICBASE /NXCOMPAT /DLL livery.obj card.obj slots.obj user32.lib cabinet.lib /IMPLIB:livery-swap.lib /OUT:livery-swap.asi || exit /b 4
link.exe /nologo card_test.obj card.obj slots.obj d3d12.lib dxgi.lib cabinet.lib /OUT:card_test.exe || exit /b 4
link.exe /nologo livery_test.obj d3d12.lib dxgi.lib user32.lib cabinet.lib /OUT:livery_test.exe || exit /b 4
.\card_test.exe "%looks%" || exit /b 5
.\livery_test.exe livery-swap.asi ..\phone-canvas.asi "%looks%" || exit /b 5
copy /y livery-swap.asi ..\..\..\kit\ >nul || exit /b 6
