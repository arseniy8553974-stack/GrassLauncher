@echo off
setlocal
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VCVARS="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS (
    if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
)
if not defined VCVARS (
    echo Не найден Visual Studio 2022 с C++ инструментами.
    echo Установите "Desktop development with C++" или соберите проект через CMake.
    exit /b 1
)

call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

if not exist build mkdir build

cl /nologo /std:c++20 /EHsc /MT /O2 /utf-8 /W3 ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
    /Ivendor /Ivendor\miniz ^
    src\main.cpp src\util.cpp src\http.cpp src\zip.cpp src\java.cpp src\launcher.cpp ^
    src\mods.cpp src\server.cpp ^
    vendor\miniz\miniz.c ^
    /Fo:build\ /Fe:GrassLauncher.exe ^
    /link /MANIFEST:EMBED winhttp.lib bcrypt.lib gdiplus.lib dwmapi.lib uxtheme.lib ole32.lib ^
    oleaut32.lib shell32.lib shlwapi.lib comctl32.lib advapi32.lib user32.lib gdi32.lib ^
    iphlpapi.lib ws2_32.lib
if errorlevel 1 (
    echo.
    echo Сборка завершилась с ошибкой.
    exit /b 1
)

echo.
echo Готово: %~dp0GrassLauncher.exe
exit /b 0
