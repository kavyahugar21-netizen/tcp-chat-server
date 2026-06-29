@echo off
REM ===========================================================================
REM run.bat - DOUBLE-CLICKABLE launcher for Windows.
REM
REM Double-click this file in File Explorer. It will, automatically:
REM   1. Move into this project's folder.
REM   2. Find whatever C build tool you have (make -> gcc -> MSVC cl).
REM   3. Build server.exe and client.exe.
REM   4. Start the chat server.
REM
REM Usage from a command prompt (optional port argument):
REM   run.bat            build + run on default port 8080
REM   run.bat 9000       build + run on port 9000
REM ===========================================================================

setlocal
cd /d "%~dp0"                REM %~dp0 = the folder this .bat lives in

echo === TCP Chat Server launcher ===
echo Detected OS: Windows
echo.

REM ----- Step 1: pick a build tool and build -------------------------------

REM Prefer make (available in MSYS2 / MinGW environments).
where make >nul 2>nul
if %ERRORLEVEL%==0 (
    echo Building with make...
    make
    if errorlevel 1 goto build_failed
    goto run
)

REM Next, try gcc directly (MinGW-w64). Link the Winsock library.
where gcc >nul 2>nul
if %ERRORLEVEL%==0 (
    echo make not found - compiling directly with gcc...
    if not exist build mkdir build
    gcc -Wall -Wextra -Iinclude -std=c11 -o build\server.exe src\server.c -lws2_32
    if errorlevel 1 goto build_failed
    gcc -Wall -Wextra -Iinclude -std=c11 -o build\client.exe src\client.c -lws2_32
    if errorlevel 1 goto build_failed
    goto run
)

REM Finally, try Microsoft's compiler cl.exe (Visual Studio Developer Prompt).
REM netcompat.h auto-links ws2_32 via #pragma, so no extra link flag is needed.
where cl >nul 2>nul
if %ERRORLEVEL%==0 (
    echo Using MSVC cl.exe...
    if not exist build mkdir build
    cl /nologo /W3 /Iinclude src\server.c /Fe:build\server.exe
    if errorlevel 1 goto build_failed
    cl /nologo /W3 /Iinclude src\client.c /Fe:build\client.exe
    if errorlevel 1 goto build_failed
    goto run
)

echo.
echo ERROR: No C compiler found.
echo Install ONE of:
echo   - MSYS2 / MinGW-w64  (gives you gcc and make)
echo   - Visual Studio with the "Desktop development with C++" workload (cl)
echo Then double-click this file again.
echo.
pause
exit /b 1

:build_failed
echo.
echo Build FAILED. See the messages above.
pause
exit /b 1

REM ----- Step 2: run -------------------------------------------------------
:run
set "PORT=%~1"
if "%PORT%"=="" set "PORT=8080"
echo.
echo Starting server on port %PORT% ...
echo In ANOTHER window, connect a client with:
echo     build\client.exe 127.0.0.1 %PORT%
echo Press Ctrl+C here to stop the server.
echo.
build\server.exe %PORT%

echo.
echo Server stopped.
pause
endlocal
