@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"
title OpenNeoUA - Build, Deploy e Manutenzione

rem ============================================================
rem OpenNeoUA_Tools.bat — Unico strumento Windows nella root OpenNeoUA\
rem
rem Uso rapido da terminale (combinabile):
rem   OpenNeoUA_Tools.bat all            Compila Engine + Launcher + Studio
rem   OpenNeoUA_Tools.bat engine         Compila solo Engine + Launcher (Ninja)
rem   OpenNeoUA_Tools.bat studio         Compila solo Studio (PyInstaller)
rem   OpenNeoUA_Tools.bat clean          Cancella Data\Build prima di compilare
rem   OpenNeoUA_Tools.bat delete         Cancella Data\Build alla fine
rem   OpenNeoUA_Tools.bat deps           Forza pip install -r requirements.txt
rem   OpenNeoUA_Tools.bat git-safe       Pulizia Git sicura
rem   OpenNeoUA_Tools.bat git-deep       Pulizia Git profonda
rem   OpenNeoUA_Tools.bat git-analysis   Analisi spazio .git (sola lettura)
rem   OpenNeoUA_Tools.bat nopause        Non attende un tasto alla fine
rem
rem Doppio clic senza argomenti -> apre il menu interattivo.
rem ============================================================

set "ROOT_DIR=%CD%"
set "DATA_DIR=%ROOT_DIR%\Data"
set "BIN_DIR=%ROOT_DIR%\bin"
set "SOURCE_DIR=%DATA_DIR%\src"
set "BUILD_DIR=%DATA_DIR%\Build"
set "STUDIO_DIR=%ROOT_DIR%\OpenNeoUAStudio"
set "MSYS2_SHELL=C:\msys64\msys2_shell.cmd"

set "DO_ENGINE="
set "DO_STUDIO="
set "DO_GIT="
set "CLEAN_FIRST="
set "DELETE_AFTER="
set "FORCE_DEPS="
set "NOPAUSE="

if "%~1"=="" goto :menu

for %%A in (%*) do (
    if /I "%%~A"=="all"          (set "DO_ENGINE=1" & set "DO_STUDIO=1")
    if /I "%%~A"=="build"        (set "DO_ENGINE=1" & set "DO_STUDIO=1")
    if /I "%%~A"=="engine"       set "DO_ENGINE=1"
    if /I "%%~A"=="studio"       set "DO_STUDIO=1"
    if /I "%%~A"=="clean"        set "CLEAN_FIRST=1"
    if /I "%%~A"=="delete"       set "DELETE_AFTER=1"
    if /I "%%~A"=="deps"         set "FORCE_DEPS=1"
    if /I "%%~A"=="git-safe"     set "DO_GIT=safe"
    if /I "%%~A"=="git-deep"     set "DO_GIT=deep"
    if /I "%%~A"=="git-analysis" set "DO_GIT=analysis"
    if /I "%%~A"=="nopause"      set "NOPAUSE=1"
)

if not defined DO_ENGINE if not defined DO_STUDIO if not defined DO_GIT (
    set "DO_ENGINE=1"
    set "DO_STUDIO=1"
)
goto :dispatch

:menu
echo ============================================================
echo        OpenNeoUA - Build, Deploy e Manutenzione Git
echo ============================================================
echo.
echo Cartella root: %ROOT_DIR%
echo.
echo   [1] Compila e aggiorna TUTTO (Engine + Launcher + Studio)
echo   [2] Compila solo Engine + Launcher (Ninja)
echo   [3] Compila solo OpenNeoUA Studio (PyInstaller)
echo   [4] Rebuild pulito da zero (cancella Data\Build e compila TUTTO)
echo   [5] Pulizia Git - SICURA (consigliata)
echo   [6] Pulizia Git - PROFONDA (con conferma)
echo   [7] Analisi spazio Git (sola lettura)
echo   [Q] Esci
echo.
choice /c 1234567Q /n /m "Scelta: "
set "PICK=%errorlevel%"
if "%PICK%"=="8" exit /b 0
if "%PICK%"=="7" (set "DO_GIT=analysis" & goto :dispatch)
if "%PICK%"=="6" (set "DO_GIT=deep" & goto :dispatch)
if "%PICK%"=="5" (set "DO_GIT=safe" & goto :dispatch)
if "%PICK%"=="4" (set "DO_ENGINE=1" & set "DO_STUDIO=1" & set "CLEAN_FIRST=1" & goto :dispatch)
if "%PICK%"=="3" (set "DO_STUDIO=1" & goto :dispatch)
if "%PICK%"=="2" (set "DO_ENGINE=1" & goto :dispatch)
set "DO_ENGINE=1"
set "DO_STUDIO=1"

:dispatch
for /f %%T in ('powershell -NoProfile -Command "[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()"') do set "T0=%%T"

if defined DO_GIT (
    call :run_git_%DO_GIT%
    if errorlevel 1 goto :failure
    goto :success
)

if defined DO_ENGINE (
    call :build_engine
    if errorlevel 1 goto :failure
)

if defined DO_STUDIO (
    call :build_studio
    if errorlevel 1 goto :failure
)

goto :success

rem ============================================================
:build_engine
rem ============================================================
echo.
echo ============================================================
echo [ENGINE + LAUNCHER] Build con CMake + Ninja
echo ============================================================

if not exist "%MSYS2_SHELL%" (
    echo [ERRORE] MSYS2 non trovato: %MSYS2_SHELL%
    exit /b 1
)
if not exist "%SOURCE_DIR%\CMakeLists.txt" (
    echo [ERRORE] CMakeLists.txt non trovato: %SOURCE_DIR%\CMakeLists.txt
    exit /b 1
)

if defined CLEAN_FIRST if exist "%BUILD_DIR%\." (
    echo [CLEAN] Rimozione Data\Build...
    rmdir /s /q "%BUILD_DIR%"
)

if not exist "%BIN_DIR%\." mkdir "%BIN_DIR%"

if not exist "%BUILD_DIR%\." mkdir "%BUILD_DIR%"

(
    echo set -e
    echo JOBS="${UA_JOBS:-8}"
    echo extra=^(^)
    echo if command -v ccache ^>/dev/null 2^>^&1; then extra+^=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache^); echo "[veloce] ccache attivo"; fi
    echo if command -v ld.lld ^>/dev/null 2^>^&1; then extra+^=(-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld^); echo "[veloce] linker lld attivo"; fi
    echo flags="-O2 -g1 -DNDEBUG"
    echo if [ -n "${UA_FULL_DEBUG:-}" ]; then flags="-O2 -g -DNDEBUG"; fi
    echo cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_C_FLAGS_RELWITHDEBINFO=$flags" "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=$flags" "${extra[@]}" -S Data/src -B Data/Build
    echo echo "[build] ninja (OpenNeoUA + OpenNeoUA_Engine) con $JOBS lavori in parallelo"
    echo ninja -C Data/Build -j"$JOBS" OpenNeoUA_Engine OpenNeoUA
) > "%BUILD_DIR%\run_build.sh"

pushd "%ROOT_DIR%" >nul 2>&1
call "%MSYS2_SHELL%" -mingw64 -defterm -here -no-start -shell bash -lc "tr -d '\r' < Data/Build/run_build.sh | bash"
set "BUILD_RC=%ERRORLEVEL%"
popd >nul 2>&1

if not "%BUILD_RC%"=="0" (
    echo [ERRORE] Build C++ fallita codice %BUILD_RC%.
    exit /b 1
)

set "BUILT_LAUNCHER=%BUILD_DIR%\OpenNeoUA.exe"
set "BUILT_ENGINE=%BUILD_DIR%\OpenNeoUA_Engine.exe"
if not exist "%BUILT_LAUNCHER%" (
    echo [ERRORE] Launcher non trovato dopo la build: %BUILT_LAUNCHER%
    exit /b 1
)
if not exist "%BUILT_ENGINE%" (
    echo [ERRORE] Engine non trovato dopo la build: %BUILT_ENGINE%
    exit /b 1
)

:wait_engine_closed
tasklist /FI "IMAGENAME eq OpenNeoUA.exe" 2>nul | find /I "OpenNeoUA.exe" >nul
if not errorlevel 1 (
    echo [ATTESA] Chiudi OpenNeoUA.exe per aggiornare l'eseguibile...
    if defined NOPAUSE exit /b 1
    pause >nul
    goto :wait_engine_closed
)
tasklist /FI "IMAGENAME eq OpenNeoUA_Engine.exe" 2>nul | find /I "OpenNeoUA_Engine.exe" >nul
if not errorlevel 1 (
    echo [ATTESA] Chiudi OpenNeoUA_Engine.exe per aggiornare l'eseguibile...
    if defined NOPAUSE exit /b 1
    pause >nul
    goto :wait_engine_closed
)

echo [DEPLOY] %ROOT_DIR%\OpenNeoUA.exe
copy /Y "%BUILT_LAUNCHER%" "%ROOT_DIR%\OpenNeoUA.exe" >nul
if errorlevel 1 (
    echo [ERRORE] Impossibile copiare OpenNeoUA.exe nella root.
    set "KEEP_BUILD=1"
    exit /b 1
)

echo [DEPLOY] %BIN_DIR%\OpenNeoUA_Engine.exe
copy /Y "%BUILT_ENGINE%" "%BIN_DIR%\OpenNeoUA_Engine.exe" >nul
if errorlevel 1 (
    echo [ERRORE] Impossibile copiare OpenNeoUA_Engine.exe in bin\.
    set "KEEP_BUILD=1"
    exit /b 1
)

rem Rimuove eventuali vecchie DLL SDL2 rimaste da build storiche
del /F /Q "%BIN_DIR%\SDL2.dll" "%BIN_DIR%\SDL2_image.dll" "%BIN_DIR%\SDL2_net.dll" "%BIN_DIR%\SDL2_ttf.dll" >nul 2>&1

echo [DLL] Sincronizzazione DLL MinGW64 necessarie in bin\...
pushd "%ROOT_DIR%" >nul 2>&1
call "%MSYS2_SHELL%" -mingw64 -defterm -here -no-start -shell bash -lc "ldd Data/Build/OpenNeoUA_Engine.exe | grep /mingw64 | awk '{print $3}' | sort -u > /tmp/openneoua_dlls.txt && while read f; do cp -f \"$f\" bin/; done < /tmp/openneoua_dlls.txt && cp -f /mingw64/bin/avdevice-*.dll /mingw64/bin/avfilter-*.dll bin/ && if ldd Data/Build/OpenNeoUA.exe | grep -q /mingw64; then echo '[AVVISO] Il Launcher dipende ancora da DLL MinGW64'; ldd Data/Build/OpenNeoUA.exe | grep /mingw64; else echo '[OK] Launcher standalone: 0 DLL MinGW64 nella root.'; fi"
set "DLL_RC=%ERRORLEVEL%"
popd >nul 2>&1

if not "%DLL_RC%"=="0" (
    echo [ERRORE] Sincronizzazione DLL non riuscita.
    set "KEEP_BUILD=1"
    exit /b 1
)

if defined DELETE_AFTER if not defined KEEP_BUILD if exist "%BUILD_DIR%\." (
    echo [CLEAN] Rimozione Data\Build...
    rmdir /s /q "%BUILD_DIR%"
)
exit /b 0

rem ============================================================
:build_studio
rem ============================================================
echo.
echo ============================================================
echo [STUDIO] Build OpenNeoUAStudio.exe (PyInstaller)
echo ============================================================

if not exist "%STUDIO_DIR%\OpenNeoUAStudio.spec" (
    echo [ERRORE] OpenNeoUAStudio.spec non trovato in %STUDIO_DIR%
    exit /b 1
)

set "PYTHON_CMD="
where py >nul 2>&1 && set "PYTHON_CMD=py"
if not defined PYTHON_CMD where python >nul 2>&1 && set "PYTHON_CMD=python"
if not defined PYTHON_CMD where python3 >nul 2>&1 && set "PYTHON_CMD=python3"
if not defined PYTHON_CMD (
    echo [ERRORE] Python non trovato nel PATH.
    exit /b 1
)
echo [OK] Python:
%PYTHON_CMD% --version

pushd "%STUDIO_DIR%" >nul 2>&1

set "NEED_DEPS=%FORCE_DEPS%"
%PYTHON_CMD% -c "import PySide6, numpy, PIL, OpenGL, coacd" >nul 2>&1
if errorlevel 1 set "NEED_DEPS=1"
if defined NEED_DEPS if exist "requirements.txt" (
    echo [INFO] Installazione dipendenze requirements.txt...
    %PYTHON_CMD% -m pip install -r "requirements.txt"
    if errorlevel 1 (popd & exit /b 1)
)

%PYTHON_CMD% -m PyInstaller --version >nul 2>&1
if errorlevel 1 (
    echo [INFO] Installazione PyInstaller...
    %PYTHON_CMD% -m pip install pyinstaller
    if errorlevel 1 (popd & exit /b 1)
)

%PYTHON_CMD% -m PyInstaller --noconfirm "OpenNeoUAStudio.spec"
if errorlevel 1 (popd & exit /b 1)

if not exist "dist\OpenNeoUAStudio.exe" (
    echo [ERRORE] dist\OpenNeoUAStudio.exe non creato.
    popd
    exit /b 1
)

:wait_studio_closed
tasklist /FI "IMAGENAME eq OpenNeoUAStudio.exe" 2>nul | find /I "OpenNeoUAStudio.exe" >nul
if not errorlevel 1 (
    echo [ATTESA] Chiudi OpenNeoUAStudio.exe per aggiornare l'eseguibile...
    if defined NOPAUSE (popd & exit /b 1)
    pause >nul
    goto :wait_studio_closed
)

copy /Y "dist\OpenNeoUAStudio.exe" "OpenNeoUAStudio.exe.new" >nul
if errorlevel 1 (popd & exit /b 1)
if exist "OpenNeoUAStudio.exe" move /Y "OpenNeoUAStudio.exe" "OpenNeoUAStudio.exe.bak" >nul
move /Y "OpenNeoUAStudio.exe.new" "OpenNeoUAStudio.exe" >nul
if errorlevel 1 (
    if exist "OpenNeoUAStudio.exe.bak" move /Y "OpenNeoUAStudio.exe.bak" "OpenNeoUAStudio.exe" >nul
    popd
    exit /b 1
)
if exist "OpenNeoUAStudio.exe.bak" del /F /Q "OpenNeoUAStudio.exe.bak" >nul 2>&1

echo [DEPLOY] %STUDIO_DIR%\OpenNeoUAStudio.exe
popd >nul 2>&1
exit /b 0

rem ============================================================
:check_git
rem ============================================================
where git >nul 2>&1
if errorlevel 1 (echo [ERRORE] Git non trovato nel PATH. & exit /b 1)
if not exist ".git" (echo [ERRORE] .git non trovato in %ROOT_DIR% & exit /b 1)
set "HAS_LFS=0"
git lfs version >nul 2>&1
if not errorlevel 1 if exist ".git\lfs" set "HAS_LFS=1"
exit /b 0

:git_sizes
powershell -NoProfile -Command "foreach($p in '.git','.git\objects','.git\lfs'){ if(Test-Path $p){ $s=(Get-ChildItem $p -Recurse -Force -File -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum; '  {0,-14} {1,10:N0} MB' -f $p,($s/1MB) } }"
exit /b 0

:run_git_analysis
call :check_git || exit /b 1
echo [GIT ANALISI] Spazio attuale:
call :git_sizes
git count-objects -vH
if "%HAS_LFS%"=="1" git lfs prune --dry-run
exit /b 0

:run_git_safe
call :check_git || exit /b 1
echo [GIT SICURA] Prima:
call :git_sizes
if "%HAS_LFS%"=="1" git lfs prune
git reflog expire --expire=30.days.ago --all
git gc --prune=30.days.ago
echo [GIT SICURA] Dopo:
call :git_sizes
exit /b 0

:run_git_deep
call :check_git || exit /b 1
echo [GIT PROFONDA] Prima:
call :git_sizes
if not defined NOPAUSE (
    choice /c SN /n /m "Procedo con pulizia profonda? (S/N): "
    if errorlevel 2 exit /b 0
)
if "%HAS_LFS%"=="1" git -c lfs.pruneoffsetdays=0 -c lfs.fetchrecentrefsdays=0 -c lfs.fetchrecentcommitsdays=0 lfs prune
git reflog expire --expire=7.days.ago --expire-unreachable=7.days.ago --all
git gc --aggressive --prune=7.days.ago
echo [GIT PROFONDA] Dopo:
call :git_sizes
exit /b 0

rem ============================================================
:success
rem ============================================================
for /f %%T in ('powershell -NoProfile -Command "[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()"') do set /a "SECS=%%T-T0"
set /a "MINS=SECS/60, REST=SECS%%60"
echo.
echo ============================================================
echo OPERAZIONE COMPLETATA (%MINS% min %REST% s)
echo ============================================================
if not defined NOPAUSE pause
exit /b 0

:failure
echo.
echo ============================================================
echo OPERAZIONE INTERROTTA - Controlla gli errori sopra.
echo ============================================================
if not defined NOPAUSE pause
exit /b 1
