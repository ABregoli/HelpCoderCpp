# Guida all'uso

- [Installazione](#installazione)
- [Modello AI](#modello-ai)
- [Primo progetto](#primo-progetto)
- [Dashboard](#dashboard)
- [Suggerimenti](#suggerimenti)
- [Applicare una modifica](#applicare-una-modifica)
- [Editor](#editor)
- [Apprendimento](#apprendimento)
- [clang-tidy](#clang-tidy)
- [Riservatezza](#riservatezza)
- [Disinstallazione](#disinstallazione)

## Installazione

Servono Windows 10 o 11 a 64 bit, Visual Studio 2022 con il carico di lavoro "Sviluppo di applicazioni desktop con C++" e [Git](https://git-scm.com/download/win).

```bat
git clone https://github.com/ABregoli/HelpCoderCpp.git
cd HelpCoderCpp
aggiorna.bat /locale /avvia
```

Il repository è privato: Git chiede l'accesso a GitHub la prima volta. La prima compilazione scarica le librerie e richiede 20-40 minuti. Il programma finisce in `HelpCoderCpp\HelpCoderCpp.exe`, dentro la cartella clonata.

### Aggiornamento

Chiudi il programma, anche dall'area di notifica, e fai doppio clic su `aggiorna.bat`. Impostazioni, modelli e memoria di apprendimento non vengono toccati.

| Comando | Effetto |
| --- | --- |
| `aggiorna.bat` | Scarica l'ultima versione, compila e installa |
| `aggiorna.bat /avvia` | Come sopra, poi avvia il programma |
| `aggiorna.bat /locale` | Compila i sorgenti già presenti, senza scaricare la versione nuova |
| `aggiorna.bat /silenzioso` | Non aspetta un tasto alla fine |

Le opzioni si possono combinare. Se qualcosa non riesce, la versione installata resta quella di prima.

## Modello AI

Il motore [llama.cpp](https://github.com/ggml-org/llama.cpp) è dentro il programma. Serve soltanto un file di modello in formato GGUF.

1. Apri **Impostazioni**, scheda **Modello AI**.
2. Lascia **llama.cpp integrato** come backend.
3. Indica un file `.gguf` che hai già e premi **Salva e carica**, oppure scegli un modello dall'elenco e premi **Scarica…**.

![Impostazioni del modello](immagini/modello-ai.png)

| Modello | Download | Memoria libera | Note |
| --- | --- | --- | --- |
| Qwen2.5-Coder 1.5B | 1,1 GB | circa 2 GB | Veloce, ma sbaglia spesso |
| Qwen2.5-Coder 7B | 4,7 GB | circa 6 GB | Consigliato |
| Qwen2.5-Coder 14B | 9,0 GB | circa 11 GB | Più preciso, lento senza scheda grafica |

Il download parte solo dopo la tua conferma. Se si interrompe riprende da dove era arrivato, e alla fine il programma controlla l'impronta SHA-256. Il modello si ricarica da solo agli avvii successivi. **Libera memoria** lo toglie dalla RAM.

Senza modello restano attive le [regole](REGOLE.md) e clang-tidy.

### Scheda grafica

Il programma usa da solo la scheda grafica, tramite Vulkan. Vanno bene le schede NVIDIA, AMD e Intel con il driver aggiornato: non serve installare altro. In alto, **Motore AI** indica `GPU`, `CPU` oppure `GPU+CPU`.

In **Impostazioni**, scheda **Modello AI**, l'opzione **Esegui il modello su** permette di scegliere:

- **Automatico**: la scheda con più memoria libera. Se il modello non ci sta tutto, il resto va su un'altra scheda dedicata, se c'è, e poi sul processore. La grafica integrata si usa solo se non ci sono schede dedicate.
- **Solo processore**.
- Una scheda precisa, se ce n'è più di una.

La scelta vale dopo **Salva e carica**. Contano i GB della scheda grafica, non la RAM. Stime con il contesto predefinito:

| Memoria della scheda | Esempio | Modello adatto |
| --- | --- | --- |
| 2 GB | GeForce MX450 | 1.5B, quasi tutto sulla scheda |
| 6 GB | GeForce RTX 2060 | 7B, quasi tutto sulla scheda |
| 12 GB o più | GeForce RTX 3060 | 14B |

Una **Dimensione del contesto** più piccola lascia più spazio al modello. Il primo caricamento dopo l'avvio è più lento, perché prepara i calcoli per la scheda.

Se un difetto del driver chiude il programma mentre carica il modello, all'avvio successivo HelpCoderCpp passa al processore e lo segnala. Aggiorna il driver e premi **Salva e carica** per riprovare.

### Ollama o un server esterno

Con **Ollama** servono i modelli già installati:

```bat
ollama pull qwen2.5-coder:1.5b
ollama pull qwen2.5-coder:7b
ollama pull qwen2.5-coder:14b
```

Il programma sceglie in base al lavoro: leggero per le verifiche rapide, medio per i bug e le spiegazioni, avanzato per l'analisi approfondita. Il codice molto complesso passa al modello superiore. Se ne manca uno, usa un altro di quelli indicati.

Con **llama.cpp server già avviato** il programma si collega a un `llama-server` in esecuzione sullo stesso computer.

### API esterna

Al posto del modello integrato puoi usare un altro motore raggiungibile via API: un server su questo computer o nella rete locale, oppure un servizio su Internet con la tua chiave. Vanno bene i servizi con un'API compatibile con OpenAI (`/chat/completions`): il menu propone clusterAI, OpenAI, Anthropic, Google Gemini, Mistral e OpenRouter, e **Altro** accetta qualsiasi indirizzo. Con `http://` sono ammessi solo questo computer e la rete locale, per esempio `http://192.168.1.20:8000/v1`.

1. In **Impostazioni**, scheda **Modello AI**, scegli **API esterna** come backend.
2. Scegli il **Servizio** e incolla la **Chiave API**, che si crea nel sito del servizio. Per un server locale è facoltativa.
3. Premi **Verifica e leggi modelli** e scegli i modelli dagli elenchi. Ne basta uno: vale anche per i campi vuoti.
4. Premi **Salva**. Il programma dice a quale server invierà il codice e chiede conferma. Se il server è su questo computer la conferma non serve.

![API esterna](immagini/api-esterna.png)

Da quel momento, mentre lavori, il programma invia da solo il codice che stai modificando, le parti del progetto collegate e, se attive, le abitudini apprese. In alto, **Motore AI** indica `API esterna`, `API in rete` oppure `API` per un server su questo computer. Tieni presente che:

- il servizio può far pagare ogni richiesta. [Realtime code](#realtime-code) ne fa una a ogni pausa: usa un modello leggero ed economico, oppure spegnilo dal pulsante in alto;
- il servizio conserva i dati secondo le proprie regole;
- la conferma vale per quell'indirizzo. Se lo cambi viene chiesta di nuovo;
- la chiave viene cifrata da Windows per il tuo account e inviata solo al server per cui l'hai inserita. **Elimina** la toglie dal computer;
- la ricerca semantica nel progetto resta sempre sul tuo computer.

Con **clusterAI** sullo stesso computer:

1. Avvia clusterAI e carica un modello.
2. Scegli il servizio **clusterAI (questo computer)**. Se hai cambiato la porta 8080 correggi l'indirizzo.
3. Premi **Verifica e leggi modelli**: il modello caricato viene scritto da solo. La chiave serve soltanto se in clusterAI è attiva l'API aperta alla rete.

HelpCoderCpp porta la **Dimensione del contesto** a 4096 token, il valore predefinito di clusterAI. Se possibile portala a 8192 in entrambi i programmi: il modello vede più codice del progetto.

Per tornare al modello locale scegli di nuovo **llama.cpp integrato**.

## Primo progetto

1. Premi **Apri progetto…** e scegli la cartella che contiene i sorgenti. Al prossimo avvio si riapre da solo. Si può anche passare la cartella come argomento: `HelpCoderCpp.exe C:\progetti\mio`.
2. Attendi l'indicizzazione, visibile alla voce **Analisi**. Puoi già lavorare nel frattempo.
3. Scrivi nel tuo editor. I suggerimenti compaiono nella dashboard.

Vengono letti i file `.cpp`, `.cc`, `.cxx`, `.c`, `.ixx`, `.cppm`, gli header, `CMakeLists.txt` e `.cmake`. Le cartelle di compilazione e di librerie esterne sono [escluse](IMPOSTAZIONI.md#categorie-ed-esclusioni).

L'analisi parte:

- mentre scrivi, solo con le regole veloci e al massimo una volta ogni 2,5 secondi (serve un [editor collegato](#editor));
- dopo una pausa di 0,9 secondi o alla chiusura di una funzione, con regole, clang-tidy e modello AI;
- subito, con **Analizza ora** o `F5`.

Senza un editor collegato il programma vede le modifiche quando salvi il file.

## Dashboard

![Dashboard](immagini/dashboard.png)

| Zona | Contenuto |
| --- | --- |
| In alto | Progetto, file, modello, stato del motore AI e dell'analisi, RAM, CPU, tempo medio di risposta |
| Al centro | **Codice** mostra il punto interessato, **Approfondimento** la spiegazione del modello |
| Di lato | Elenco dei suggerimenti aperti |
| In basso | **Errori**, **Avvisi**, **Miglioramenti**, **Statistiche**, **Storico** delle analisi, **Modifiche** applicate |

La finestra ha tre modalità:

- **Completa**: tutti i pannelli.
- **Compatta**: solo suggerimenti e stato del motore.
- **Riduci**: una piccola finestra mobile con lo stato e il numero di suggerimenti. Un clic riapre la modalità compatta.

**In primo piano** la tiene sopra le altre finestre. Nelle impostazioni si aggancia a un bordo dello schermo o si sposta su un altro monitor. La chiusura la lascia nell'area di notifica; per uscire usa **Esci** dal menu dell'icona.

## Suggerimenti

Un clic apre il suggerimento con problema, motivo tecnico, codice interessato, soluzione, codice alternativo ed effetti collaterali.

| Pulsante | Effetto |
| --- | --- |
| **Accetta** | Lo segna come utile. Non cambia il file |
| **Rifiuta** | Lo toglie dall'elenco e lo registra come non gradito |
| **Visualizza codice** | Mostra il punto nel file |
| **Applica modifica** | Apre il confronto. È attivo solo se c'è una modifica pronta |
| **Ignora per ora** | Lo nasconde per un'ora |
| **Approfondisci** | Chiede al modello una spiegazione. Sotto puoi scrivere altre domande e premere **Chiedi** |

La gravità va da **Info** a **Miglioramento**, **Avviso**, **Errore** e **Critico**. I suggerimenti del modello AI possono essere sbagliati: leggi sempre il motivo prima di accettare.

## Domande sul codice

Nella modalità completa, la scheda **Domande** al centro apre una conversazione con il modello AI. Scrivi la domanda e premi Invio; Maiusc+Invio va a capo.

Il modello riceve il file corrente (tutto, o le righe attorno al cursore se è troppo grande), le parti del progetto che somigliano alla domanda e gli ultimi scambi della conversazione. Non vede quindi l'intero progetto in una volta: per una risposta precisa apri il file che ti interessa e nomina funzioni e classi.

**Interrompi** ferma la risposta, **Nuova** azzera la conversazione. La conversazione non viene salvata e si azzera anche quando apri un altro progetto. Una domanda ha la precedenza sull'analisi in corso, che riparte dopo. Il modello non modifica i file.

## Applicare una modifica

![Confronto](immagini/confronto.png)

1. **Applica modifica** apre il confronto fra codice originale e proposto.
2. **Accetta modifica** approva tutto. Per approvarne solo una parte clicca sui blocchi colorati e premi **Accetta selezione**.
3. **Applica tutte le modifiche approvate** scrive nel file.

Fino al terzo passaggio non cambia nulla. Prima di scrivere il programma verifica che il codice interessato sia ancora quello confrontato e salva una copia del file. Se il codice è cambiato, segnala il conflitto e non scrive.

Se il file è aperto in un editor collegato, la modifica passa dall'editor: resta non salvata e si annulla con `Ctrl+Z`.

Per tornare indietro apri la scheda **Modifiche**, seleziona la riga e premi **Ripristina la versione precedente**. Il ripristino si ferma se nel frattempo hai modificato il file, e indica dove si trova la copia.

## Editor

| Editor | Collegamento |
| --- | --- |
| Qualsiasi | Nessuna installazione: il programma legge i file quando li salvi |
| Visual Studio 2022 | L'estensione la installa `aggiorna.bat`. Senza `aggiorna.bat` apri `extensions\visualstudio\HelpCoder.vsix` con un doppio clic, a Visual Studio chiuso |
| VS Code | Copia `extensions\vscode` in `%USERPROFILE%\.vscode\extensions\helpcoder-cpp` e riavvia VS Code |
| CLion, Qt Creator, altri | Non c'è ancora un'estensione. Si può scrivere con il [protocollo documentato](PROTOCOLLO_EDITOR.md) |

L'estensione trasmette il codice non salvato e la posizione del cursore, solo verso questo computer. Il file dev'essere dentro il progetto aperto in HelpCoderCpp.

### Realtime code

Con un editor collegato, il programma legge il codice mentre lo scrivi, anche non salvato. A ogni breve pausa propone come continuare: la proposta compare nel punto del cursore, semitrasparente, e può avere più righe. Non fa parte del file finché non l'accetti.

| Azione | Tasti |
| --- | --- |
| Accetta | `Tab` |
| Nascondi | `Esc` |
| Accetta con l'elenco di IntelliSense aperto, in Visual Studio | `Ctrl+Alt+Invio` |
| Ignora | Continua a scrivere |

Quando l'elenco di IntelliSense è aperto, `Tab` ed `Esc` riguardano l'elenco.

La modalità è attiva da subito e si accende o spegne con **Realtime code**, in alto nella dashboard, oppure in Impostazioni, scheda **Apprendimento e rete**. Serve il modello AI caricato e adatto al completamento, come tutti quelli della [tabella](#modello-ai). Le proposte passano davanti all'analisi in corso, che poi riprende da dove era. Se arrivano tardi, usa un modello più piccolo: per scrivere conta più la velocità.

### Suggerimenti nel codice

Con un editor collegato i suggerimenti compaiono anche a fine riga, semitrasparenti. Non fanno parte del file.

![Suggerimenti in VS Code](immagini/suggerimenti-editor.png)

| Azione | Tasti, con il cursore sulla riga |
| --- | --- |
| Accetta | `Ctrl+Alt+Invio` |
| Rifiuta | `Ctrl+Alt+Backspace` |

Gli stessi comandi compaiono passando il mouse. Si accettano così solo le modifiche di una riga, visibili per intero; per le altre si apre il confronto. In VS Code la tavolozza dei comandi contiene anche "HelpCoder: analizza il file corrente" e "HelpCoder: ricollega".

I testi si disattivano con **Mostra i suggerimenti nel codice, in trasparenza**, in Impostazioni, scheda **Apprendimento e rete**.

## Apprendimento

Il programma ricorda come reagisci ai suggerimenti e ricava dal codice stile dei nomi, indentazione, librerie e costrutti preferiti. Queste informazioni ordinano i suggerimenti e accompagnano le richieste al modello.

- Dopo circa tre rifiuti recenti una regola smette di comparire, se non l'hai anche accettata. Errori, problemi critici e suggerimenti del modello AI non vengono mai nascosti così.
- I riscontri perdono peso con il tempo: dopo 90 giorni valgono la metà.
- Una modifica fatta a mano conta come positiva solo se riproduce la proposta o risolve il problema. Completare una riga o cambiare altro codice non conta.

La finestra **Apprendimento** mostra preferenze e riscontri recenti.

| Pulsante | Effetto |
| --- | --- |
| **Escludi questo progetto** | Non registra più nulla per il progetto aperto |
| **Esporta dataset…** | Scrive i file per un fine-tuning o LoRA, da eseguire a parte ([formato](DATI.md#dataset-per-il-fine-tuning)) |
| **Azzera preferenze** | I riscontri passati non influenzano più i suggerimenti, ma restano esportabili |
| **Elimina la memoria** | Cancella riscontri, esempi e preferenze di tutti i progetti. Non si può annullare |

## clang-tidy

Installa il componente "Strumenti Clang C++ per Windows" di Visual Studio: il programma lo trova da solo. Per risultati precisi serve `compile_commands.json`, che CMake crea con il generatore Ninja:

```bat
cmake -S . -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
```

Senza quel file clang-tidy può non trovare gli header; in quel caso restano visibili solo i suoi avvisi. Gli header non vengono analizzati da soli.

## Riservatezza

- Con le impostazioni predefinite il codice non lascia il computer. Ollama e llama-server sono ammessi solo su `127.x.x.x`, `localhost` e `::1`.
- Con un'[API esterna](#api-esterna) il codice viene inviato al servizio che hai scelto e confermato, a nessun altro.
- Nessuna telemetria. Oltre all'API esterna, il programma accede a Internet solo per scaricare un modello, dopo la tua conferma.
- Il codice generato non viene mai eseguito.
- Vengono letti e modificati solo i file dentro la cartella del progetto.
- **Consenti i collegamenti di rete**, se disattivato, chiude ogni collegamento, compresi quelli con gli editor e con l'API esterna. Il modello integrato continua a funzionare.
- Il database e le copie di sicurezza contengono parti del tuo codice. Vedi [dove si trovano](DATI.md#cartelle).

## Disinstallazione

Chiudi il programma ed elimina la cartella clonata. Per togliere anche i dati elimina `%APPDATA%\HelpCoderCpp` (impostazioni, database, copie di sicurezza) e `%LOCALAPPDATA%\HelpCoderCpp` (modelli). Le estensioni si rimuovono dall'editor.
