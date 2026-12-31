@echo off
setlocal
set "here=%~dp0"
set "tp=%here%..\third_party"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 2
if not exist "%here%out" mkdir "%here%out"
pushd "%here%out"

cl.exe /nologo /O2 /MT /c /D_CRT_SECURE_NO_WARNINGS /I"%tp%\zlib" ^
  "%tp%\zlib\adler32.c" "%tp%\zlib\crc32.c" "%tp%\zlib\inffast.c" ^
  "%tp%\zlib\inflate.c" "%tp%\zlib\inftrees.c" "%tp%\zlib\zutil.c"
if errorlevel 1 exit /b 3

cl.exe /nologo /O2 /MT /c /D_CRT_SECURE_NO_WARNINGS /I"%tp%\zopfli\src\zopfli" ^
  "%tp%\zopfli\src\zopfli\blocksplitter.c" "%tp%\zopfli\src\zopfli\cache.c" ^
  "%tp%\zopfli\src\zopfli\deflate.c" "%tp%\zopfli\src\zopfli\gzip_container.c" ^
  "%tp%\zopfli\src\zopfli\hash.c" "%tp%\zopfli\src\zopfli\katajainen.c" ^
  "%tp%\zopfli\src\zopfli\lz77.c" "%tp%\zopfli\src\zopfli\squeeze.c" ^
  "%tp%\zopfli\src\zopfli\tree.c" "%tp%\zopfli\src\zopfli\util.c" ^
  "%tp%\zopfli\src\zopfli\zlib_container.c" "%tp%\zopfli\src\zopfli\zopfli_lib.c"
if errorlevel 1 exit /b 4

cl.exe /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /W4 /guard:cf /I"%here%." /I"%tp%\zlib" /I"%tp%\zopfli\src\zopfli" "%here%CarBox-Setup.cpp" adler32.obj crc32.obj inffast.obj inflate.obj inftrees.obj zutil.obj blocksplitter.obj cache.obj deflate.obj gzip_container.obj hash.obj katajainen.obj lz77.obj squeeze.obj tree.obj util.obj zlib_container.obj zopfli_lib.obj /Fe:CarBox-Setup.exe /link /DYNAMICBASE /NXCOMPAT
if errorlevel 1 exit /b 5

popd
echo Built %here%out\CarBox-Setup.exe
