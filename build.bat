@echo off
setlocal

:: --- CONFIG (edit if your paths differ) ---
set RAYLIB_DIR=.\raylib
set SRC=main.c
set OUTPUT=index
set SHELL=shell.html
:: ------------------------------------------

set RAYLIB_LIB=%RAYLIB_DIR%\build-web\raylib\libraylib.a
if not exist "%RAYLIB_LIB%" (
    echo [2/4] Building raylib for web - first time only...
    emcmake cmake -S "%RAYLIB_DIR%" -B "%RAYLIB_DIR%\build-web" -DPLATFORM=Web -DCMAKE_BUILD_TYPE=Release
    cmake --build "%RAYLIB_DIR%\build-web"
    if not exist "%RAYLIB_LIB%" (
        echo ERROR: raylib build failed.
        pause
        exit /b 1
    )
    echo raylib built OK!
) else (
    echo [2/4] raylib already built, skipping.
)

echo [3/4] Compiling %SRC% for web...

emcc -o %OUTPUT%.html %SRC% -Os -Wall "%RAYLIB_LIB%" -I "%RAYLIB_DIR%\src" -L "%RAYLIB_DIR%\build-web\raylib" -s USE_GLFW=3 -s ASYNCIFY -s TOTAL_STACK=64MB -s INITIAL_MEMORY=128MB -DPLATFORM_WEB --shell-file %SHELL% --preload-file assets

if %ERRORLEVEL% NEQ 0 (
    echo ERROR: Compilation failed!
    pause
    exit /b 1
)

echo [4/4] Done! Starting server...
echo.
echo    http://localhost:8000/%OUTPUT%.html
echo    Ctrl+C to stop
echo.
emrun %OUTPUT%.html
endlocal

