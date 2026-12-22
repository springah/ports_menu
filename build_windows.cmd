@echo off
rem Builds the library, the unit tests and the test host on Windows with clang and Ninja, at below-normal priority,
rem in .\build. Usage: build_windows.cmd <folder with imgui.h> [<SDL3 source folder>]
setlocal
if "%~1"=="" (
  echo usage: build_windows.cmd ^<folder with imgui.h^> [^<SDL3 source folder^>]
  exit /b 2
)
set "IMGUI=%~1"
set "SDL3=%~2"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo no Visual Studio with the C++ tools was found
  exit /b 2
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 2
if exist "%ProgramFiles%\LLVM\bin\clang++.exe" set "PATH=%ProgramFiles%\LLVM\bin;%PATH%"
if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "PATH=%ProgramFiles%\CMake\bin;%PATH%"
cmake -S "%~dp0." -B "%~dp0build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang -DCMAKE_RC_COMPILER=llvm-rc -DPMENU_IMGUI_DIR="%IMGUI%" -DPMENU_SDL3_DIR="%SDL3%" || exit /b 1
start "" /b /belownormal /wait cmake --build "%~dp0build" -j 4 || exit /b 1
