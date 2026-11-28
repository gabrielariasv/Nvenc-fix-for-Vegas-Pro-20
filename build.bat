@echo off
setlocal
cd /d "%~dp0"

:: Change with your MSVC install location
:: Prefer a modern vcvars64 environment (ignore ancient MSDEV cl on PATH).
if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    goto :compile
)
if exist "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    goto :compile
)
if exist "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    goto :compile
)

where cl >nul 2>&1
if %errorlevel% neq 0 (
    echo ERROR: MSVC x64 tools not found.
    exit /b 1
)

:compile
if not exist build\release mkdir build\release
if not exist build\debug mkdir build\debug

echo Building RELEASE...
cl /nologo /W4 /O2 /LD /Fe:build\release\nvEncodeAPI64.dll /Fo:build\release\ src\shim.c /I src /link /DEF:nvEncodeAPI64.def /OUT:build\release\nvEncodeAPI64.dll
if errorlevel 1 exit /b 1

echo Building DEBUG (always logs)...
cl /nologo /W4 /O2 /LD /DSHIM_DEBUG /Fe:build\debug\nvEncodeAPI64.dll /Fo:build\debug\ src\shim.c /I src /link /DEF:nvEncodeAPI64.def /OUT:build\debug\nvEncodeAPI64.dll
if errorlevel 1 exit /b 1

echo.
echo OK:
echo   build\release\nvEncodeAPI64.dll
echo   build\debug\nvEncodeAPI64.dll
endlocal
