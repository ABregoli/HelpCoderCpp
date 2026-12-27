# HelpCoderCpp

Assistente C++ locale per Windows 11. Osserva il codice mentre lo scrivi, lo analizza con regole proprie, clang-tidy e un modello AI che gira sul tuo computer, propone correzioni da una dashboard separata dall'editor e completa il codice nel punto in cui stai scrivendo. Il codice non esce dal computer, a meno che tu non scelga di usare un'[API esterna](docs/GUIDA.md#api-esterna).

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

La prima compilazione scarica le librerie, fissate a versioni precise, e richiede 20-40 minuti. Il programma finisce in `HelpCoderCpp\HelpCoderCpp.exe`.

Per aggiornare chiudi il programma e fai doppio clic su `aggiorna.bat`. Impostazioni e memoria di apprendimento non vengono toccate.

## Primi passi

1. In **Impostazioni**, scheda **Modello AI**, indica un file `.gguf` che hai già oppure scegli un modello e premi **Scarica…**. Per suggerimenti utili serve almeno la versione 7B, meglio con una [scheda grafica](docs/GUIDA.md#scheda-grafica) da almeno 6 GB. La scheda grafica viene usata da sola se c'è. Senza modello restano attive le regole statiche e clang-tidy. In alternativa puoi collegare un'[API esterna](docs/GUIDA.md#api-esterna) con la tua chiave.
2. Premi **Apri progetto…** e scegli la cartella.
3. Scrivi nel tuo editor. L'analisi parte dopo una pausa, alla chiusura di una funzione o con `F5`.
4. Apri un suggerimento per leggere problema, motivo e soluzione. **Applica modifica** mostra il confronto: il file cambia solo dopo la tua approvazione, e si può ripristinare.

Con un [editor collegato](docs/GUIDA.md#editor) il programma analizza anche il codice non salvato e mostra i suggerimenti semitrasparenti a fine riga:

![Suggerimenti in VS Code](docs/immagini/suggerimenti-editor.png)

## Documentazione

| Per usarlo | Per svilupparlo |
| --- | --- |
| [Guida all'uso](docs/GUIDA.md) | [Sviluppo](docs/SVILUPPO.md) |
| [Impostazioni](docs/IMPOSTAZIONI.md) | [Architettura](docs/ARCHITETTURA.md) |
| [Regole di analisi](docs/REGOLE.md) | [Dati](docs/DATI.md) |
| [Soluzione dei problemi](docs/PROBLEMI.md) | [Protocollo per gli editor](docs/PROTOCOLLO_EDITOR.md) |

L'[indice](docs/README.md) riporta anche che cosa non è ancora stato provato.

## Riservatezza

Tutto gira sul tuo computer, senza telemetria. Il programma usa Internet in due casi, sempre dopo la tua conferma: per scaricare un modello e per inviare il codice a un'API esterna, se decidi di attivarla. Il codice generato non viene mai eseguito e nessun file cambia senza approvazione. I [dettagli](docs/GUIDA.md#riservatezza) sono nella guida.
