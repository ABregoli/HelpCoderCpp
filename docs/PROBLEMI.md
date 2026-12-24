# Soluzione dei problemi

- [Installazione e aggiornamento](#installazione-e-aggiornamento)
- [Modello AI](#modello-ai)
- [Suggerimenti e modifiche](#suggerimenti-e-modifiche)
- [Editor](#editor)
- [Log](#log)

## Installazione e aggiornamento

| Messaggio o sintomo | Che cosa fare |
| --- | --- |
| Manca Git | Installalo da [git-scm.com](https://git-scm.com/download/win) e apri un nuovo prompt dei comandi |
| Manca Visual Studio 2022 con il carico di lavoro… | Apri Visual Studio Installer e aggiungi "Sviluppo di applicazioni desktop con C++" |
| Manca CMake | Aggiungi il componente "Strumenti CMake C++ per Windows" |
| Ci sono modifiche locali non salvate in Git | Salvale con `git commit`, oppure compila quello che hai con `aggiorna.bat /locale` |
| Aggiornamento non riuscito | Controlla la connessione e l'accesso a GitHub: il repository è privato. Succede anche con commit locali non presenti su GitHub |
| HelpCoderCpp è aperto | Chiudilo con **Esci** dall'icona nell'area di notifica, poi esegui `aggiorna.bat /locale` |
| La compilazione non trova una libreria | La prima volta serve Internet. Se il download si è interrotto elimina la cartella `build` e riprova |
| HelpCoderCpp è già aperto | Può restare in esecuzione una sola copia: cercala nell'area di notifica |

## Modello AI

| Messaggio o sintomo | Che cosa fare |
| --- | --- |
| Scegli il file del modello (.gguf)… | Indica un file o scaricane uno in **Impostazioni**, scheda **Modello AI** |
| File del modello non trovato | Il file è stato spostato o cancellato: sceglilo di nuovo |
| Il file scelto non è un modello GGUF | Servono modelli in formato GGUF. I file `.safetensors` non vanno bene |
| Il file del modello è danneggiato o incompleto | Scaricalo di nuovo |
| Il modello non è stato caricato | Prova un modello più piccolo o riduci la **Dimensione del contesto**: di solito manca memoria |
| Il codice da analizzare supera il contesto del modello | Aumenta la **Dimensione del contesto** |
| Il modello non ha restituito una risposta strutturata | Capita con i modelli piccoli. L'analisi successiva riprova; un modello 7B sbaglia meno |
| Scaricamento interrotto | Premi di nuovo **Scarica…**: riprende da dove era arrivato |
| Il file scaricato non corrisponde al modello pubblicato | Il file è stato eliminato: scaricalo di nuovo |
| Questa versione di Windows non comprende curl | Scarica il modello con il browser e selezionalo con **Sfoglia…** |
| Server AI non raggiungibile | Riguarda Ollama e i server esterni: avvia il server e controlla l'indirizzo, poi **Verifica e leggi modelli** |
| Modello non installato | Con Ollama: `ollama pull nome-del-modello` |
| API esterna non attiva: conferma l'invio del codice | Apri **Impostazioni**, scheda **Modello AI**, e premi **Salva**: il programma chiede il consenso |
| … non accetta la chiave API | La chiave è sbagliata, scaduta o di un altro servizio. Incollala di nuovo |
| … ha rifiutato la richiesta: limite di utilizzo raggiunto o credito esaurito | Controlla credito e limiti nel sito del servizio. Spegnere **Realtime code** riduce molto le richieste |
| Modello non disponibile su … | Scegli il nome dall'elenco di **Verifica e leggi modelli** |
| Il codice da analizzare supera il contesto di … | La **Dimensione del contesto** dev'essere uguale a quella del server. In alternativa aumentala nel server |
| API esterna non raggiungibile | Controlla Internet e l'indirizzo. Un certificato non valido viene sempre rifiutato |
| … ha esaurito i token prima di rispondere | Aumenta la **Lunghezza massima risposta** o scegli un modello più leggero |
| Le risposte sono lente | Controlla **Motore AI**: con `CPU` è normale. Usa il modello 1.5B o una [scheda grafica](GUIDA.md#scheda-grafica) |
| Eseguito sul processore: nessuna scheda grafica utilizzabile | Aggiorna il driver dal sito di NVIDIA, AMD o Intel. La scheda deve supportare Vulkan 1.2 |
| Eseguito sul processore: la memoria libera di … non basta | Chiudi giochi e programmi grafici, scegli un modello più piccolo o riduci la **Dimensione del contesto** |
| Eseguito sul processore: l'ultima volta la scheda grafica ha chiuso il programma | Aggiorna il driver e premi **Salva e carica** per riprovare |
| Eseguito sul processore: la scheda grafica non è riuscita a caricare il modello | Di solito manca memoria sulla scheda. Riprova con **Salva e carica** |
| Eseguito sul processore: questa versione del programma non usa la scheda grafica | È stato compilato senza Vulkan: esegui di nuovo `aggiorna.bat` con Internet attivo |

Se il programma si chiude anche dopo aver aggiornato il driver, scegli **Solo processore** in **Esegui il modello su**: il driver Vulkan non viene più avviato.

## Suggerimenti e modifiche

| Messaggio o sintomo | Che cosa fare |
| --- | --- |
| Non compare nessun suggerimento | Controlla che il progetto sia aperto, che il file non sia in una [cartella esclusa](IMPOSTAZIONI.md#categorie-ed-esclusioni) e che la categoria sia attiva. Premi `F5` |
| Compaiono solo dopo il salvataggio | Serve un [editor collegato](GUIDA.md#editor) |
| Una regola non compare più | L'hai rifiutata più volte. **Apprendimento** › **Azzera preferenze** la riattiva |
| Il codice è cambiato dopo l'analisi: la modifica non è più applicabile | Premi **Analizza ora** e usa il nuovo suggerimento |
| Conflitto: il codice è cambiato dopo l'approvazione | Il file non è stato toccato. Analizza di nuovo |
| Ripristino annullato per non perdere il tuo lavoro | Il file è stato modificato dopo la patch. Il messaggio indica dove si trova la copia originale |
| clang-tidy non trovato | Installa "Strumenti Clang C++ per Windows" o indica il percorso nelle impostazioni |
| clang-tidy non trova un header | Genera [`compile_commands.json`](GUIDA.md#clang-tidy) |

## Editor

| Sintomo | Che cosa fare |
| --- | --- |
| Realtime code non propone nulla | In alto **Motore AI** dev'essere pronto e il file dentro il progetto aperto. In mezzo a una riga già scritta non arrivano proposte |
| Realtime code propone in ritardo | Scarica il modello 1.5B, più veloce, e controlla che **Motore AI** indichi `GPU` |
| `aggiorna.bat` non installa l'estensione | Chiudi Visual Studio e apri `extensions\visualstudio\HelpCoder.vsix` con un doppio clic |
| L'estensione non si collega | HelpCoderCpp dev'essere aperto, con **Consenti i collegamenti di rete** e **Accetta il collegamento degli editor** attivi. In VS Code usa "HelpCoder: ricollega" |
| Collegamento con gli editor non attivo | La porta può essere occupata: cambiala nelle impostazioni |
| Il file non appartiene al progetto aperto | Apri in HelpCoderCpp la stessa cartella usata nell'editor |
| Non si vedono i testi semitrasparenti | Attiva **Mostra i suggerimenti nel codice, in trasparenza** |
| I dati sono in una cartella diversa | In VS Code indica il percorso di `editor.json` in `helpcoder.connectionFile` |

## Log

Il log è in `%APPDATA%\HelpCoderCpp\logs\helpcoder.log`. Per avere più dettagli imposta **Livello del log** su debug o trace e ripeti l'operazione. I download dei modelli hanno un file a parte, `download.log`.

Il log resta sul computer. Prima di condividerlo controlla che non contenga percorsi o nomi riservati.
