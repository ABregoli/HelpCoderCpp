@echo off
rem Scarica da GitHub l'ultima versione di HelpCoderCpp, la compila con Visual Studio 2022 e la installa.
rem Uso:  aggiorna.bat            aggiorna, compila, installa
rem       aggiorna.bat /avvia     come sopra, poi avvia il programma
rem       aggiorna.bat /locale    compila i sorgenti presenti, senza scaricare nulla
rem Impostazioni, memoria e dati restano in %APPDATA%\HelpCoderCpp e non vengono toccati.

rem Il file si aggiorna da solo durante "git pull": si lavora su una copia temporanea.
if /i not "%~1"=="--copia" (
    copy /y "%~f0" "%TEMP%\helpcoder_aggiorna.bat" >nul || exit /b 1
    "%TEMP%\helpcoder_aggiorna.bat" --copia "%~dp0." %*
)

setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
set "ROOT=%~f2"
set "AVVIA="
set "LOCALE="
set "PAUSA=1"
for %%A in (%3 %4 %5) do (
    if /i "%%~A"=="/avvia" set "AVVIA=1"
    if /i "%%~A"=="/locale" set "LOCALE=1"
    if /i "%%~A"=="/silenzioso" set "PAUSA="
)
cd /d "%ROOT%" || goto :errore
if not exist "CMakeLists.txt" (
    echo Questo file va eseguito dalla cartella di HelpCoderCpp.
    goto :errore
)

where git >nul 2>nul || (
    echo Manca Git. Installalo da https://git-scm.com/download/win e riprova.
    goto :errore
)
if defined LOCALE goto :compila

echo [1/4] Scarico l'ultima versione...
if not exist ".git" (
    echo Questa cartella non proviene da "git clone": non posso aggiornarla.
    echo Per compilare i sorgenti presenti usa: aggiorna.bat /locale
    goto :errore
)
rem Le modifiche locali non vengono mai sovrascritte.
git diff --quiet HEAD -- || (
    echo Ci sono modifiche locali non salvate in Git. Salvale con "git commit" o annullale, poi riprova.
    git status --short
    goto :errore
)
git pull --ff-only || (
    echo Aggiornamento non riuscito: controlla la connessione, l'accesso a GitHub o eventuali commit locali.
    goto :errore
)

:compila
echo [2/4] Cerco Visual Studio 2022 e CMake...
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
set "VSDIR="
for /f "usebackq delims=" %%I in (`vswhere -version "[17.0,18.0)" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VSDIR=%%I"
if not defined VSDIR (
    echo Manca Visual Studio 2022 con il carico di lavoro "Sviluppo di applicazioni desktop con C++".
    goto :errore
)
set "CMAKE=cmake"
where cmake >nul 2>nul || set "CMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not "%CMAKE%"=="cmake" if not exist "%CMAKE%" (
    echo Manca CMake: aggiungi il componente "Strumenti CMake C++ per Windows" di Visual Studio.
    goto :errore
)

echo [3/4] Compilo. La prima volta servono alcuni minuti e la connessione per le librerie.
"%CMAKE%" -S . -B build -G "Visual Studio 17 2022" -A x64 -DHC_BUILD_TESTS=OFF || goto :errore
"%CMAKE%" --build build --config Release --parallel || goto :errore

echo [4/4] Installo in "%ROOT%\HelpCoderCpp"...
tasklist /fi "imagename eq HelpCoderCpp.exe" 2>nul | find /i "HelpCoderCpp.exe" >nul && (
    echo HelpCoderCpp è aperto: chiudilo, anche dall'area di notifica, e riprova con: aggiorna.bat /locale
    goto :errore
)
"%CMAKE%" --install build --config Release --component app --prefix "%ROOT%\HelpCoderCpp" || goto :errore

echo.
echo Aggiornamento completato: "%ROOT%\HelpCoderCpp\HelpCoderCpp.exe"
if defined AVVIA start "" "%ROOT%\HelpCoderCpp\HelpCoderCpp.exe"
if defined PAUSA pause
exit /b 0

:errore
echo.
echo Aggiornamento interrotto. La versione installata non è stata modificata.
if defined PAUSA pause
exit /b 1
