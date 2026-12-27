# Architettura

Ogni modulo è una libreria statica con dipendenze dichiarate in `cmake/Modules.cmake`: un `#include` non previsto non si collega.

| Modulo | Compito |
| --- | --- |
| `utils` | File, hash, testo, log, processi esterni, misure di RAM e CPU |
| `core` | Tipi condivisi, impostazioni JSON, code di lavoro, contratto fra logica e interfaccia |
| `database` | SQLite, migrazioni, archivio di progetti, analisi e suggerimenti |
| `monitoring` | File modificati, buffer degli editor, scelta del momento dell'analisi |
| `analyzer` | Tree-sitter, regole statiche e predittive, clang-tidy |
| `context` | Indice del progetto, ricerca semantica, contesto per il modello |
| `ai` | Interfaccia dei backend, llama.cpp come libreria, Ollama e llama-server, API esterne, download dei modelli, scelta del modello, richieste e risposte |
| `learning` | Riscontri, preferenze, abitudini, dataset |
| `patch` | Differenze, verifica, copia di sicurezza, applicazione, ripristino |
| `integration` | Server locale per gli editor |
| `ui` | Dashboard FLTK. Conosce solo `core` e il calcolo delle differenze |
| `app` | Collega i moduli |

## Dalla modifica al suggerimento

1. `CodeMonitor` riceve il testo dal disco o dall'editor e `ChangeScheduler` decide quando analizzarlo.
2. `AnalysisService` analizza la sintassi ed esegue le regole.
3. In parallelo partono clang-tidy e l'aggiornamento dell'indice, poi la richiesta al modello con il contesto trovato.
4. `SuggestionBoard` riceve i risultati, li riporta sul testo attuale, elimina i doppioni e riconosce i riscontri impliciti.
5. La dashboard e l'editor ricevono l'elenco aggiornato.

## Thread

| Thread | Lavoro |
| --- | --- |
| Main | Solo FLTK |
| Monitoring | Modifiche e debounce |
| Parsing | Sintassi e regole |
| Clang | clang-tidy, che può durare secondi |
| Context | Indice e recupero del contesto. Durante l'indicizzazione completa serve le richieste urgenti fra un file e l'altro |
| AI | Una richiesta alla volta |
| Caricamento del modello | Solo mentre legge il file GGUF; llama.cpp usa poi propri thread di calcolo, metà di quelli logici |
| Database | Unico thread che usa SQLite e la bacheca dei suggerimenti |
| Patch | Scritture sui file, una alla volta |
| Completion | Completamenti del codice, uno alla volta |
| Editor | Socket locali |

`WorkerQueue` ordina per priorità (errori sintattici, problemi critici, suggerimenti locali, analisi approfondita, architettura). Un lavoro con la stessa chiave sostituisce il precedente e ne ferma l'esecuzione. Una domanda dell'utente interrompe l'analisi AI in corso, che riparte dopo.

## Scelte

- **Le risposte AI sono ancorate al testo reale.** Il modello indica la riga copiandola; se non esiste, il suggerimento si scarta. Una patch che introduce errori di sintassi viene tolta.
- **Il contenuto dei file è trattato come dato** nelle richieste al modello, non come istruzioni.
- **llama.cpp è dentro il processo** (`LlamaModel`). Niente porte né programmi da installare, e funziona a rete disattivata. In cambio un errore fatale della libreria o del driver grafico chiude anche HelpCoderCpp: per questo la scheda grafica si prova sotto `GpuTrial`, che lascia un segno sul disco, e dopo una chiusura si riparte dal processore.
- **I completamenti non aspettano l'analisi.** `LlamaModel` tiene due conversazioni nello stesso contesto: `complete()` si inserisce fra un token e l'altro di `chat()`, e nessuna delle due deve rileggere il proprio testo. `CompletionPoint` decide dove fermarsi e toglie ciò che è già scritto dopo il cursore.
- **Le API esterne sono un consenso, non solo un'opzione.** `AiEngine` rifiuta il backend finché `externalApproved` non coincide con l'indirizzo configurato. `ApiHttp` verifica il certificato e non segue i reindirizzamenti; su Windows usa WinHTTP, quindi certificati e proxy di sistema, senza altre librerie. Le chiavi stanno in `ApiKeys`, fuori dalle impostazioni e dal database, legate a un solo server.
- **Un solo protocollo per tutti i servizi.** `ExternalBackend` parla `/chat/completions` e ricorda per ogni modello i parametri rifiutati, invece di tenere un elenco dei modelli che invecchierebbe.
- **La ripartizione fra schede e processore è una funzione pura** (`planGpu`), verificata senza una scheda.
- **Il formato della risposta è imposto da una grammatica** ricavata dallo schema JSON (`grammarFromSchema`): anche un modello piccolo risponde con dati leggibili.
- **Vettori lessicali per impostazione predefinita.** La ricerca semantica funziona senza un modello apposito; se ne può indicare uno.
- **clang-tidy sul codice non salvato** tramite un file system virtuale: il progetto non viene toccato. I soli header non vengono analizzati direttamente.
- **Le modifiche ai file aperti passano dall'editor**, che le rende annullabili e rifiuta quelle superate.
- **Accettare non significa solo cliccare.** Una modifica manuale diventa riscontro positivo solo se riproduce la proposta o risolve il problema; completamenti e modifiche non collegate non contano.

## Aggiungere un backend AI

Implementa `hc::ai::IAiBackend` e registralo:

```cpp
hc::ai::BackendFactory factory;
factory.add("nome", [](const auto& endpoint) { return std::make_unique<MioBackend>(endpoint); });
hc::app::AppController controller(paths, dashboard, factory);
```

Le prove con un modello reale sono descritte in [Sviluppo](SVILUPPO.md#test).
