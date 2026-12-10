@echo off
REM Formula Trusting-Trust Bootstrap Seed — Windows x86-64 PE32+ runner (cmd.exe)
REM
REM Requires ZERO installed build tools: uses only built-in `certutil` and `fc`.
REM Usage: bootstrap\seed\windows\bootstrap.cmd [out_dir]

setlocal enabledelayedexpansion
set "SCRIPT_DIR=%~dp0"
pushd "%SCRIPT_DIR%.."
set "SEED_DIR=%CD%"
cd ..\..
set "REPO_ROOT=%CD%"
popd
if "%~1"=="" (
    set "OUT_DIR=%SEED_DIR%\out_windows"
) else (
    set "OUT_DIR=%~1"
)
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"
pushd "%OUT_DIR%"
set "OUT_DIR=%CD%"
popd

echo [Stage 0] Decoding windows\hex0.hex with built-in certutil...
certutil -f -decodehex "%SCRIPT_DIR%hex0.hex" "%OUT_DIR%\hex0.exe" >nul
if errorlevel 1 exit /b 1

echo [Stage 0] Verifying hex0.exe self-reproduction from windows\hex0.hex0...
"%OUT_DIR%\hex0.exe" "%SCRIPT_DIR%hex0.hex0" "%OUT_DIR%\hex0_gen2.exe"
if errorlevel 1 exit /b 1
fc /b "%OUT_DIR%\hex0.exe" "%OUT_DIR%\hex0_gen2.exe" >nul
if errorlevel 1 (
    echo FAIL: hex0.exe self-reproduction mismatch!
    exit /b 1
)
echo   OK: hex0.exe == hex0.exe(hex0.hex0)

echo [Stage 1] Building hex2.exe from windows\hex2.hex0 using hex0.exe...
"%OUT_DIR%\hex0.exe" "%SCRIPT_DIR%hex2.hex0" "%OUT_DIR%\hex2.exe"
if errorlevel 1 exit /b 1

echo [Stage 1] Verifying hex2.exe self-rebuild fixed point...
"%OUT_DIR%\hex2.exe" "%SCRIPT_DIR%hex2.hex0" "%OUT_DIR%\hex2_gen2.exe"
if errorlevel 1 exit /b 1
fc /b "%OUT_DIR%\hex2.exe" "%OUT_DIR%\hex2_gen2.exe" >nul
if errorlevel 1 (
    echo FAIL: hex2.exe fixed-point mismatch!
    exit /b 1
)
echo   OK: hex2.exe == hex2.exe(hex2.hex0)

echo [Stage 2] Building m0.exe from windows\m0.hex2 using hex2.exe...
"%OUT_DIR%\hex2.exe" "%SCRIPT_DIR%m0.hex2" "%OUT_DIR%\m0.exe"
if errorlevel 1 exit /b 1
echo   OK: m0.exe built

echo [Stage 3] Building fm0.exe using m0.exe + hex2.exe...
"%OUT_DIR%\m0.exe" "%SEED_DIR%\common\x86_64.def" "%SCRIPT_DIR%fm0.m0" "%OUT_DIR%\fm0.hex2"
if errorlevel 1 exit /b 1
"%OUT_DIR%\hex2.exe" "%OUT_DIR%\fm0.hex2" "%OUT_DIR%\fm0.exe"
if errorlevel 1 exit /b 1
echo   OK: fm0.exe built

echo [Verify] Compiling Formula-0 tests with fm0.exe...
"%OUT_DIR%\fm0.exe" "%SEED_DIR%\tests\hello.fm" "%OUT_DIR%\hello.hex2"
if errorlevel 1 exit /b 1
"%OUT_DIR%\fm0.exe" "%SEED_DIR%\tests\fib.fm" "%OUT_DIR%\fib.hex2"
if errorlevel 1 exit /b 1
"%OUT_DIR%\fm0.exe" "%SEED_DIR%\tests\hex0_fm0.fm" "%OUT_DIR%\hex0_fm0.hex2"
if errorlevel 1 exit /b 1

echo [Stage 4] Building windows\fm1.exe Formula-1 compiler using fm0.exe + hex2.exe...
copy /b "%SEED_DIR%\fm1\fm1_os_windows.fm" + "%SEED_DIR%\fm1\fm1_core.fm" "%OUT_DIR%\fm1_windows.fm" >nul
if errorlevel 1 exit /b 1
"%OUT_DIR%\fm0.exe" --pe "%OUT_DIR%\fm1_windows.fm" "%OUT_DIR%\fm1.hex2"
if errorlevel 1 exit /b 1
"%OUT_DIR%\hex2.exe" "%OUT_DIR%\fm1.hex2" "%OUT_DIR%\fm1.exe"
if errorlevel 1 exit /b 1
echo   OK: fm1.exe built

echo [Stage 5] Building windows\fm2.exe Formula-2 compiler using fm1.exe + hex2.exe...
"%OUT_DIR%\fm1.exe" --target windows -o "%OUT_DIR%\fm2.hex2" ^
    "%SEED_DIR%\fm2\os_windows.fm" ^
    "%SEED_DIR%\fm2\ast.fm" ^
    "%SEED_DIR%\fm2\lexer.fm" ^
    "%SEED_DIR%\fm2\parser.fm" ^
    "%SEED_DIR%\fm2\loader.fm" ^
    "%SEED_DIR%\fm2\checker.fm" ^
    "%SEED_DIR%\fm2\checker_body.fm" ^
    "%SEED_DIR%\fm2\x64.fm" ^
    "%SEED_DIR%\fm2\codegen.fm" ^
    "%SEED_DIR%\fm2\codegen_expr.fm" ^
    "%SEED_DIR%\fm2\output.fm" ^
    "%SEED_DIR%\fm2\main.fm"
if errorlevel 1 exit /b 1
"%OUT_DIR%\hex2.exe" "%OUT_DIR%\fm2.hex2" "%OUT_DIR%\fm2.exe"
if errorlevel 1 exit /b 1
echo   OK: fm2.exe built

echo [Stage 6] Building Stage 1 compiler (src\stage1 -^> stage1.exe) using fm2.exe...
pushd "%REPO_ROOT%"
"%OUT_DIR%\fm2.exe" --target windows build src\stage1 -o "%OUT_DIR%\stage1.exe"
set "STAGE1_ERR=%ERRORLEVEL%"
popd
if not "%STAGE1_ERR%"=="0" exit /b %STAGE1_ERR%
echo   OK: stage1.exe built

echo All Windows PE32+ zero-C bootstrap stages verified in %OUT_DIR%.
endlocal
