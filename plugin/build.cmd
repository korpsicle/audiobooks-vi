@echo off
rem Builds audiobooks-vi.asi, the core tests and abplay into plugin\build. Needs VS Build Tools and the VISE SDK at ..\..\VISE.
rem   plugin\build.cmd         all
rem   plugin\build.cmd cli     only abplay, the player without the game
rem   plugin\build.cmd tests   only the tests (no VISE needed)
setlocal
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR echo Visual Studio's C++ build tools weren't found & exit /b 1
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
set /p VERSION=<..\VERSION
set "FLAGS=/nologo /std:c++20 /EHsc /O2 /MT /W4 /WX /permissive- /utf-8 /DUNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src"
set "CORE="
for %%f in (src\core\*.cpp) do call set "CORE=%%CORE%% %%f"
set "LIBS=mfplat.lib mfreadwrite.lib mfuuid.lib mf.lib ole32.lib shlwapi.lib shell32.lib propsys.lib uuid.lib windowscodecs.lib"
if not exist build\core mkdir build\core
cl %FLAGS% /MP /c %CORE% /Fo:build\core\ || exit /b 1
if not "%~1"=="tests" cl %FLAGS% src\cli\main.cpp build\core\*.obj /Fo:build\cli.obj /Fe:build\abplay.exe /link %LIBS% || exit /b 1
if "%~1"=="cli" exit /b 0
cl %FLAGS% ..\tests\core_test.cpp build\core\*.obj /Fo:build\ /Fe:build\core_test.exe /link %LIBS% || exit /b 1
cl %FLAGS% ..\tests\player_test.cpp build\core\*.obj /Fo:build\ /Fe:build\player_test.exe /link %LIBS% || exit /b 1
if "%~1"=="tests" exit /b 0
if not exist "..\..\VISE\sdk\include\vise.hpp" echo The VISE SDK isn't at ..\..\VISE & exit /b 1
cl %FLAGS% /LD /DABVI_VERSION=\"%VERSION%\" /external:I "..\..\VISE\sdk\include" /external:W0 src\game\plugin.cpp build\core\*.obj /Fo:build\ /Fe:build\audiobooks-vi.asi /link %LIBS% || exit /b 1
