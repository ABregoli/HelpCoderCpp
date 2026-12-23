# Prova l'estensione installata dentro Visual Studio 2022: scrive codice, attende la proposta e la accetta con Tab.
# Richiede Windows PowerShell 5, una sessione con desktop e il pacchetto già installato.
$ErrorActionPreference = 'Stop'
$data = Join-Path $env:TEMP 'helpcoder-prova'
$log = Join-Path $data 'messaggi.jsonl'
Remove-Item $data -Recurse -Force -ErrorAction SilentlyContinue
[Environment]::SetEnvironmentVariable('HELPCODER_HOME', $data, 'User')  # Visual Studio non parte da questo processo
$env:HELPCODER_HOME = $data
$server = Start-Process node -ArgumentList "`"$PSScriptRoot\programma.js`"", "`"$data`"" -PassThru -NoNewWindow

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Win {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
}
'@

# Visual Studio rifiuta le chiamate mentre è occupato: si riprova.
function Wait-Until([string]$what, [scriptblock]$test, [int]$seconds = 60) {
    $end = (Get-Date).AddSeconds($seconds)
    $last = $null
    do {
        try { $r = & $test; if ($r) { return $r } } catch { $last = $_ }
        Start-Sleep -Milliseconds 250
    } while ((Get-Date) -lt $end)
    throw "Tempo scaduto: $what. $last"
}
function Messages { Get-Content $log -Encoding UTF8 | ForEach-Object { $_ | ConvertFrom-Json } }
function Text { $d = $script:dte.ActiveDocument.Object('TextDocument'); $d.StartPoint.CreateEditPoint().GetText($d.EndPoint) }
function Handle { (Get-Process devenv | Where-Object MainWindowHandle -ne 0 | Select-Object -First 1).MainWindowHandle }
function Press([string]$keys) {
    [void][Win]::SetForegroundWindow((Handle))
    [System.Windows.Forms.SendKeys]::SendWait($keys)
}
function Screen {
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $image = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $g = [System.Drawing.Graphics]::FromImage($image)
    $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $g.Dispose()
    $image
}
# Rettangolo che racchiude i punti diversi fra due schermate.
function Difference($a, $b) {
    $x0 = $y0 = 100000; $x1 = $y1 = -1
    for ($y = 0; $y -lt $a.Height; $y += 2) { for ($x = 0; $x -lt $a.Width; $x += 3) {
        if ($a.GetPixel($x, $y) -ne $b.GetPixel($x, $y)) {
            if ($x -lt $x0) { $x0 = $x }; if ($x -gt $x1) { $x1 = $x }; if ($y -lt $y0) { $y0 = $y }; if ($y -gt $y1) { $y1 = $y }
        } } }
    [pscustomobject]@{ X = $x0; Y = $y0; Width = $x1 - $x0; Height = $y1 - $y0 }
}
function Wait-Proposal([string]$text) {
    [void](Wait-Until "proposta '$text'" { $m = @(Messages | Where-Object type -eq 'complete'); $m.Count -and $m[-1].proposed -like "$text*" })
    Start-Sleep -Milliseconds 700
}

$dte = $null
try {
    [void](Wait-Until 'avvio del server' { Test-Path (Join-Path $data 'editor.json') })
    $dte = New-Object -ComObject VisualStudio.DTE.17.0
    Wait-Until 'finestra' { $dte.MainWindow.Visible = $true; $dte.MainWindow.WindowState = 2; $true } 120 | Out-Null
    $file = Join-Path $data 'prova.cpp'
    [IO.File]::WriteAllText($file, "int somma(int a, int b);`r`n`r`nint totale() {`r`n}`r`n`r`nint altro(int uno, int due) {`r`n    return 0;`r`n}`r`n")
    Wait-Until 'apertura del file' { [void]$dte.ItemOperations.OpenFile($file); $true } 120 | Out-Null
    [void](Wait-Until "collegamento dell'estensione" { @(Messages | Where-Object type -eq 'buffer').Count } 180)
    'Estensione collegata: ' + (Messages | Where-Object type -eq 'hello').editor
    Start-Sleep 5  # IntelliSense prepara il file

    # 1. Proposta di più righe, accettata con il vero tasto Tab.
    Wait-Until 'cursore' { $dte.MainWindow.Activate(); $dte.ActiveDocument.Activate(); $dte.ActiveDocument.Selection.MoveToLineAndOffset(3, 15); $true } | Out-Null
    [void][Win]::SetForegroundWindow((Handle))
    Start-Sleep 1
    'In primo piano: ' + ([Win]::GetForegroundWindow() -eq (Handle))
    Press '{ENTER}'
    Wait-Proposal 'int parziale'
    $with = Screen
    Press '{ESC}'
    Start-Sleep -Milliseconds 700
    $without = Screen
    $d = Difference $with $without
    "Proposta disegnata in $d"
    if ($d.Height -lt 30 -or $d.Width -lt 60) { throw 'La proposta di tre righe non si vede' }
    if ((Text) -match 'parziale') { throw 'Esc non deve inserire nulla' }
    Press ' '
    Wait-Proposal 'int parziale'
    Press '{TAB}'
    [void](Wait-Until 'accettazione con Tab' { (Text) -match "int totale\(\) \{\r\n\s+int parziale = 1;\r\n\s*parziale \+= 2;\r\n\s*return parziale;\r\n\}" } 10)

    # 2. Dentro una chiamata, davanti alla parentesi che Visual Studio aggiunge da solo; si scrive parte della proposta.
    Wait-Until 'cursore' { $dte.ActiveDocument.Selection.GotoLine(9); $dte.ActiveDocument.Selection.EndOfLine(); $true } | Out-Null
    $line = $dte.ActiveDocument.Selection.CurrentLine
    Press '{ENTER}'
    Press 'somma{(}'
    Wait-Proposal 'uno, due'
    Press 'u'
    Start-Sleep -Milliseconds 100
    Press '^%{ENTER}'
    [void](Wait-Until 'accettazione con Ctrl+Alt+Invio' { (Text) -match 'somma\(uno, due\)?' } 10)

    # 3. Senza proposte Tab resta quello di sempre.
    $before = (Text).Length
    Press '{END}{TAB}'
    [void](Wait-Until 'Tab normale' { (Text).Length -gt $before } 10)
    'Prova superata'
}
catch {
    "ERRORE: $_"
    if ($dte) { try { '--- testo'; Text } catch { "$_" } }
    '--- messaggi'
    if (Test-Path $log) { Get-Content $log -Encoding UTF8 -Tail 12 | ForEach-Object { $_.Substring(0, [Math]::Min(400, $_.Length)) } }
    '--- registro di Visual Studio'
    Get-ChildItem "$env:APPDATA\Microsoft\VisualStudio\17.0_*\ActivityLog.xml" -ErrorAction SilentlyContinue | ForEach-Object { Select-String -Path $_ -Pattern 'HelpCoder|<type>Error' -Context 0, 4 | Select-Object -Last 15 }
    Get-ChildItem "$env:LOCALAPPDATA\Microsoft\VisualStudio\17.0_*\ComponentModelCache\*.err" -ErrorAction SilentlyContinue | ForEach-Object { Select-String -Path $_ -Pattern 'HelpCoder' -Context 0, 3 | Select-Object -First 10 }
    exit 1
}
finally {
    if ($dte) { try { $dte.ActiveDocument.Saved = $true; $dte.Quit() } catch { } }
    Stop-Process -Id $server.Id -ErrorAction SilentlyContinue
    [Environment]::SetEnvironmentVariable('HELPCODER_HOME', $null, 'User')
}
