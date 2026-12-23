# HelpCoderCpp

Assistente C++ locale per Windows 11. Osserva il codice mentre lo scrivi, lo analizza con regole proprie, clang-tidy e un modello AI che gira sul tuo computer, e propone correzioni da una dashboard separata dall'editor. Nessuna riga di codice esce dal computer.

![Dashboard](docs/immagini/dashboard.png)

## Installazione

Servono:

- Windows 10 o 11 a 64 bit
- Visual Studio 2022 con "Sviluppo di applicazioni desktop con C++"
- [Git](https://git-scm.com/download/win)

Il motore AI, [llama.cpp](https://github.com/ggml-org/llama.cpp), è compilato dentro il programma: non c'è altro da installare.

```bat
git clone https://github.com/ABregoli/HelpCoderCpp.git
cd HelpCoderCpp
aggiorna.bat /locale /avvia
```

La prima compilazione scarica le librerie, fissate a versioni precise, e richiede 10-20 minuti. Il programma finisce in `HelpCoderCpp\HelpCoderCpp.exe`.

### Aggiornamento

Doppio clic su `aggiorna.bat`: scarica l'ultima versione da GitHub, compila e installa. Si ferma se hai modifiche locali non salvate in Git o se il programma è aperto. Impostazioni e memoria di apprendimento stanno in `%APPDATA%\HelpCoderCpp` e non vengono toccate.

### Modello AI

1. In **Impostazioni**, scheda **Modello AI**, lascia **llama.cpp integrato**.
2. Indica un file `.gguf` che hai già e premi **Salva e carica**, oppure scegli un modello e premi **Scarica…**.

![Impostazioni del modello](docs/immagini/modello-ai.png)

Il modello si carica nella memoria di HelpCoderCpp, senza server né porte di rete, e si ricarica da solo agli avvii successivi. **Libera memoria** lo toglie. Il download parte solo dopo la tua conferma, riprende se si interrompe e controlla l'impronta SHA-256 del file. I modelli finiscono in `%LOCALAPPDATA%\HelpCoderCpp\models`.

I modelli da 1,5 miliardi di parametri sono veloci ma sbagliano spesso. Per suggerimenti utili serve almeno la versione 7B, meglio con una scheda grafica. Senza modello restano attive le regole statiche e clang-tidy.

#### Scheda grafica

Senza altri passaggi il modello usa il processore. Per usare una scheda NVIDIA, AMD o Intel:

```bat
winget install KhronosGroup.VulkanSDK
winget install Python.Python.3.13
aggiorna.bat /locale
```

`aggiorna.bat` li trova da solo e aggiunge il supporto Vulkan; la prima volta impiega alcuni minuti in più. Se il modello non sta tutto nella memoria della scheda, il resto va sul processore. Le impostazioni indicano dove è in esecuzione. Chi ha il CUDA Toolkit può scegliere CUDA configurando con `-DHC_GPU=CUDA`.

#### In alternativa, Ollama o un server

```bat
ollama pull qwen2.5-coder:1.5b
ollama pull qwen2.5-coder:7b
ollama pull qwen2.5-coder:14b
```

Con Ollama il programma sceglie da solo: leggero per le verifiche rapide, medio per i bug, avanzato per l'architettura. Se ne hai installato uno solo, usa quello.

Per un `llama-server` già attivo scegli **llama.cpp server già avviato**.

## Uso

1. **Apri progetto** e scegli la cartella.
2. Scrivi nel tuo editor. L'analisi parte dopo una pausa, alla chiusura di una funzione o con **Analizza ora** (F5).
3. Apri un suggerimento per leggere problema, motivo, soluzione ed effetti collaterali.
4. **Applica modifica** mostra il confronto. Il file cambia solo dopo **Accetta modifica** e **Applica tutte le modifiche approvate**.
5. La scheda **Modifiche** ripristina la versione precedente.

Prima di scrivere, il programma verifica che il codice interessato non sia cambiato e salva una copia. In caso di conflitto non scrive nulla.

### Editor

| Editor | Collegamento |
| --- | --- |
| Qualsiasi | Legge i file quando li salvi. |
| VS Code | Copia `extensions/vscode` in `%USERPROFILE%\.vscode\extensions\helpcoder-cpp` e riavvia. Trasmette codice non salvato e cursore. |
| Visual Studio 2022 | Compila `extensions/visualstudio` (serve "Sviluppo di estensioni di Visual Studio") e apri il `.vsix`. |
| CLion, Qt Creator, altri | Estensione da scrivere con il [protocollo documentato](docs/PROTOCOLLO_EDITOR.md). |

Con un editor collegato i suggerimenti compaiono anche nel codice, a fine riga e semitrasparenti. Il file cambia solo se accetti:

![Suggerimenti in VS Code](docs/immagini/suggerimenti-editor.png)

| | VS Code | Visual Studio 2022 |
| --- | --- | --- |
| Accetta | `Ctrl+Alt+Invio` sulla riga, o passa il mouse | `Ctrl+Alt+Invio` sulla riga, o passa il mouse |
| Rifiuta | `Ctrl+Alt+Backspace`, o passa il mouse | `Ctrl+Alt+Backspace`, o passa il mouse |

Si accettano così le modifiche di una sola riga, visibili per intero. Le altre aprono il confronto. L'opzione **Mostra i suggerimenti nel codice, in trasparenza** è in Impostazioni, scheda **Apprendimento e rete**.

### Apprendimento

Il programma ricorda suggerimenti accettati, rifiutati e corretti, ricava stile e librerie preferite e adatta i suggerimenti. Dopo rifiuti ripetuti smette di proporre una regola, tranne errori e problemi critici. La finestra **Apprendimento** mostra i dati e permette di cancellarli, escludere il progetto o esportarli per un fine-tuning LoRA, da eseguire a parte.

### Analisi con clang-tidy

Installa il componente "Strumenti Clang C++ per Windows" di Visual Studio: il programma lo trova da solo. Un altro percorso si indica nelle impostazioni. Per risultati precisi serve `compile_commands.json` (`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` con il generatore Ninja).

## Riservatezza

- Il motore AI accetta solo indirizzi `127.x.x.x`, `localhost` e `::1`.
- Nessuna telemetria. L'unico accesso a Internet è il download di un modello, solo se lo chiedi e lo confermi.
- Il codice generato non viene mai eseguito.
- La rete si può spegnere del tutto nelle impostazioni, anche verso il computer stesso.
- Legge e modifica solo file dentro la cartella del progetto.
- Il database locale contiene porzioni del tuo codice. **Elimina la memoria** cancella i dati di apprendimento.

## Compilazione e test

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

L'architettura è descritta in [docs/ARCHITETTURA.md](docs/ARCHITETTURA.md).
