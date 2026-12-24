# Impostazioni

Si aprono con **Impostazioni** nella dashboard e valgono dopo **Salva**. Fuori dai limiti indicati il valore viene riportato al limite più vicino.

## Modello AI

| Opzione | Predefinito | Note |
| --- | --- | --- |
| Usa il modello AI | Sì | Se disattivato restano regole e clang-tidy |
| Backend AI | llama.cpp integrato | Oppure Ollama, llama.cpp server già avviato o un'[API esterna](GUIDA.md#api-esterna) |
| Temperatura | 0,2 | Da 0 a 2. Valori bassi danno risposte più prevedibili |
| Dimensione del contesto (token) | 8192 | Da 2048 a 262144. Valori alti richiedono più memoria |
| Lunghezza massima risposta | 2048 | Da 128 a 32768 token, al massimo metà del contesto |

Con **llama.cpp integrato**:

| Opzione | Note |
| --- | --- |
| File del modello (.gguf) | Si sceglie con **Sfoglia…** e si carica con **Salva e carica** |
| Oppure scarica un modello | Vedi la [tabella dei modelli](GUIDA.md#modello-ai) |
| Esegui il modello su | Automatico, Solo processore o una [scheda grafica](GUIDA.md#scheda-grafica) precisa |

Con **Ollama** o **llama.cpp server già avviato**:

| Opzione | Predefinito | Note |
| --- | --- | --- |
| URL del server locale | `http://127.0.0.1:11434` per Ollama, `http://127.0.0.1:8080` per llama.cpp | Solo `localhost`, `127.x.x.x` o `::1` |
| Modello leggero (analisi veloce) | `qwen2.5-coder:1.5b` | Verifiche rapide |
| Modello medio (ricerca bug) | `qwen2.5-coder:7b` | Bug e spiegazioni |
| Modello avanzato (architettura) | `qwen2.5-coder:14b` | Analisi approfondita |
| Modello per la ricerca semantica | Vuoto | Vuoto: indice lessicale interno, senza modello |
| Tempo massimo (secondi) | 180 | Da 5 a 3600 |

Con **API esterna**:

| Opzione | Predefinito | Note |
| --- | --- | --- |
| Servizio | OpenAI | Riempie l'indirizzo. **Altro** per un servizio non in elenco |
| Indirizzo dell'API | `https://api.openai.com/v1` | `https://` verso qualsiasi server, `http://` solo verso questo computer o la rete locale. Senza percorso viene usato `/v1` |
| Chiave API | Vuota | Salvata cifrata, una per server. Facoltativa per i server locali. Se è già salvata il campo resta vuoto |
| Modello leggero, medio, avanzato | Vuoti | Gli stessi compiti della tabella precedente. Ne basta uno |
| Tempo massimo (secondi) | 180 | Da 5 a 3600 |

Alla **Lunghezza massima risposta** si aggiungono 4096 token, che i modelli capaci di ragionare consumano prima di rispondere. Con un server su questo computer o in rete locale la risposta usa solo lo spazio che resta nella **Dimensione del contesto**, che dev'essere uguale a quella del server. Se un modello rifiuta un parametro, per esempio la temperatura, il programma riprova senza.

**Verifica e leggi modelli** prova il collegamento ed elenca i modelli disponibili. Non invia codice.

## Analisi

| Opzione | Predefinito | Note |
| --- | --- | --- |
| Analizza durante la digitazione | Sì | Solo regole veloci |
| Analizza dopo una pausa | Sì | |
| Analizza alla chiusura di una funzione | Sì | |
| Debounce (ms) | 900 | Pausa che fa partire l'analisi. Da 100 a 30000 |
| Frequenza analisi (ms) | 2500 | Intervallo minimo durante la digitazione. Da 500 a 60000 |
| Scansione dei file (ms) | 700 | Da 200 a 10000. Serve solo se il sistema non segnala le modifiche |
| Profondità dell'analisi | Standard | Vedi sotto |
| Analisi predittiva | Sì | [Regole](REGOLE.md#predittive) che anticipano i problemi |
| Usa clang-tidy | Sì | |
| Percorso di clang-tidy | `clang-tidy` | Il solo nome attiva la ricerca automatica |
| Dettaglio dei suggerimenti | Normale | Sintetico, Normale o Dettagliato. Vale per il modello AI |
| Lingua delle spiegazioni | Italiano | Italiano o English |

| Profondità | Che cosa esegue |
| --- | --- |
| Immediata | Regole immediate, predittive se attive, e modello AI. Senza regole approfondite né clang-tidy |
| Standard | Tutte le regole, clang-tidy e modello AI |
| Approfondita | Come Standard, ma chiede al modello anche un esame dell'architettura |

## Categorie ed esclusioni

Le undici categorie sono sintassi, bug, memoria, concorrenza, architettura, ridondanza, ottimizzazione, convenzioni, prestazioni, sicurezza e coerenza. Sono tutte attive.

| Opzione | Predefinito |
| --- | --- |
| Directory escluse | `build*; out; .git; .vs; third_party; external; node_modules; _deps; cmake-build-*` |
| File esclusi | Nessuno |

I modelli si separano con `;`. `*` sostituisce qualunque testo dentro un nome, `**` attraversa anche le cartelle, `?` vale un carattere. Un modello senza `/` si confronta con il nome, uno con `/` con il percorso dalla radice del progetto: `*.generated.h`, `src/vecchio/**`.

## Apprendimento e rete

| Opzione | Predefinito | Note |
| --- | --- | --- |
| Apprendimento automatico | Sì | Registra decisioni e abitudini |
| Usa le preferenze apprese nei suggerimenti | Sì | |
| Progetti esclusi | Nessuno | Cartelle separate da `;` |
| Consenti i collegamenti di rete | Sì | No: nessun collegamento, API esterna compresa, e nessun download. Il modello integrato funziona lo stesso |
| Accetta il collegamento degli editor | Sì | |
| Mostra i suggerimenti nel codice, in trasparenza | Sì | |
| Realtime code: proponi il completamento mentre scrivi | Sì | Vedi la [guida](GUIDA.md#realtime-code). C'è anche un pulsante nella dashboard |
| Porta per gli editor | 47831 | Da 1024 a 65535 |
| Livello del log | info | trace, debug, info, warning, error, critical |

## Aspetto

| Opzione | Predefinito | Note |
| --- | --- | --- |
| Tema grafico | Scuro | Scuro o Chiaro |
| Posizione dashboard | Libera | Oppure agganciata al bordo sinistro, destro, superiore o inferiore |
| Monitor | 1 | Da 1 a 16 |
| Larghezza suggerimenti | 460 | Da 300 a 1200 pixel |
| Altezza pannello analisi | 210 | Da 110 a 900 pixel |
| Tieni sempre in primo piano | No | |
| Alla chiusura resta nell'area di notifica | Sì | |

## File JSON

Le impostazioni si trovano in `%APPDATA%\HelpCoderCpp`, nei file `settings.json` e `models.json`. Modificali a programma chiuso. Un file illeggibile viene rinominato in `.bak` e sostituito con i valori predefiniti. Gli esempi completi sono in [config/](../config).

Alcune scelte sono disponibili solo qui:

| Chiave | Significato |
| --- | --- |
| `analysis.clangTidyChecks` in `settings.json` | Controlli di clang-tidy. Predefinito: `-*,clang-diagnostic-*,clang-analyzer-*,bugprone-*,concurrency-*,performance-*` |
| `network.editorPort` uguale a `0` | Porta scelta dal sistema; le estensioni la leggono da `editor.json` |
