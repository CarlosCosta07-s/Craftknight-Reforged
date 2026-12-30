@echo off
rem Craftknight Reforged - build the separate Experimental Remaster app.
rem Drag your own USA ROM (.gba) onto this file.
setlocal
cd /d "%~dp0"
if "%~1"=="" (
  echo Arraste a sua ROM USA .gba para cima deste arquivo.
  pause & exit /b 1
)
set "MSYS=C:\msys64"
if not exist "%MSYS%\usr\bin\bash.exe" (
  echo Instalando o MSYS2...
  winget install -e --id MSYS2.MSYS2
)
if not exist "%MSYS%\usr\bin\bash.exe" (
  echo Instale o MSYS2 em C:\msys64 e rode de novo.
  pause & exit /b 1
)
set MSYSTEM=MINGW64
set CHERE_INVOKING=1
set "ROM=%~f1"
"%MSYS%\usr\bin\bash.exe" -lc "pacman -S --needed --noconfirm git mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-SDL2 mingw-w64-x86_64-zlib mingw-w64-x86_64-python && BUILD_REMASTER=1 ./build.sh \"$(cygpath -u \"$ROM\")\" && cp -u /mingw64/bin/SDL2.dll /mingw64/bin/libgcc_s_seh-1.dll /mingw64/bin/libstdc++-6.dll /mingw64/bin/libwinpthread-1.dll /mingw64/bin/zlib1.dll build/"
if errorlevel 1 ( echo A compilacao experimental falhou. & pause & exit /b 1 )
echo.
echo Pronto: build\CraftknightRemaster.exe
pause
