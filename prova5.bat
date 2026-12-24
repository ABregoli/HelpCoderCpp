@echo off
chcp 65001 >nul
set "ROOT=%CD%"
set "VSDIR=C:\Program Files\Microsoft Visual Studio\2022\Enterprise"
set "PAUSA="
echo [5/5] Estensione per Visual Studio 2022...
set "VSIX=%ROOT%\extensions\visualstudio\HelpCoder.vsix"
set "VSIXFATTO=%LOCALAPPDATA%\HelpCoderCpp\HelpCoder.vsix"
fc /b "%VSIX%" "%VSIXFATTO%" >nul 2>nul && (
    echo Già installata.
    goto :fine
)
if defined PAUSA tasklist /fi "imagename eq devenv.exe" 2>nul | find /i "devenv.exe" >nul && (
    echo Salva il lavoro e chiudi Visual Studio, poi premi un tasto per installare l'estensione.
    pause >nul
)
rem Visual Studio, anche dopo la chiusura, lascia per un po' processi di servizio (MSBuild) che bloccano
rem l'installazione: si fanno terminare, ma solo se Visual Studio è chiuso, per non perdere lavoro non salvato.
set "CHIUDI=/shutdownprocesses"
tasklist /fi "imagename eq devenv.exe" 2>nul | find /i "devenv.exe" >nul && set "CHIUDI="
start "" /wait "%VSDIR%\Common7\IDE\VSIXInstaller.exe" /quiet %CHIUDI% /logFile:helpcoder-estensione.log "%VSIX%"
rem 1001: questa versione è già presente.
if errorlevel 1 if not errorlevel 1001 goto :estensione
if errorlevel 1002 goto :estensione
if not exist "%LOCALAPPDATA%\HelpCoderCpp" mkdir "%LOCALAPPDATA%\HelpCoderCpp"
copy /y "%VSIX%" "%VSIXFATTO%" >nul
echo Installata.
goto :fine
:estensione
echo Estensione non installata. Chiudi Visual Studio e apri questo file con un doppio clic: "%VSIX%"
echo Dettagli in "%TEMP%\helpcoder-estensione.log"

:fine
echo.
echo Aggiornamento completato: "%ROOT%\HelpCoderCpp\HelpCoderCpp.exe"
exit /b 0
