# Protocollo per gli editor

HelpCoderCpp ascolta su `127.0.0.1` (porta predefinita 47831). Ogni messaggio è un oggetto JSON su una riga, UTF-8, terminato da `\n`. Un messaggio non può superare 32 MiB.

## Collegamento

Il programma scrive `editor.json` nella propria cartella dati (`%APPDATA%\HelpCoderCpp`, oppure `$HELPCODER_HOME`):

```json
{ "protocol": 1, "port": 47831, "token": "64 cifre esadecimali" }
```

Entro cinque secondi dal collegamento l'editor invia:

```json
{"type":"hello","protocol":1,"token":"…","editor":"Nome editor"}
```

e riceve `{"type":"welcome","protocol":1,"project":"C:/progetto"}`. Con un token errato riceve `error` e viene scollegato. Il token impedisce ad altri programmi e alle pagine web di leggere il codice o proporre modifiche.

## Dall'editor

| type | Campi | Quando |
| --- | --- | --- |
| `buffer` | `path`, `text`, `version`, `cursorLine` | All'apertura e dopo le modifiche, anche non salvate. Conviene raggruppare quelle entro circa 100 ms. |
| `cursor` | `path`, `cursorLine` | Il cursore si è spostato. |
| `close` | `path` | Documento chiuso: torna a valere il file su disco. |
| `analyze` | `path` | L'utente chiede l'analisi. |
| `accept` | `path`, `id`, `version` | L'utente accetta un testo mostrato accanto al codice. |
| `review` | `path`, `id` | L'utente chiede il confronto di un suggerimento. |
| `dismiss` | `path`, `id` | L'utente rifiuta un suggerimento. |
| `complete` | `id`, `path`, `before`, `after` | L'editor chiede come continuare nel punto del cursore. |
| `editResult` | `id`, `ok`, `error` | Risposta ad `applyEdit`. |
| `ping` | | Risponde `pong`. |

`path` è assoluto; i file fuori dal progetto aperto vengono ignorati. Le righe partono da 1. `version` è un intero che cambia a ogni modifica.

## Verso l'editor

`suggestions` elenca tutti i suggerimenti attuali di un file e sostituisce l'elenco precedente:

```json
{"type":"suggestions","path":"…","items":[{"id":7,"line":12,"endLine":12,"severity":"error","category":"memory","title":"…","description":"…","rule":"delete-mismatch","hasPatch":true}]}
```

`severity`: `info`, `improvement`, `warning`, `error`, `critical`.

Lo stesso messaggio contiene `inline`, i testi da mostrare semitrasparenti a fine riga, al più uno per riga. È vuoto se l'opzione è disattivata nelle impostazioni:

```json
"inline":[{"id":7,"line":12,"text":"→ delete[] p;","severity":"error","complete":true}]
```

Con `complete` vero `text` mostra tutta la modifica, che riguarda una sola riga: l'editor può offrire "Accetta" e inviare `accept` con la versione del documento che l'utente sta vedendo. Il programma risponde con `applyEdit`. Con `complete` falso `text` è solo il titolo: l'editor offre il confronto e invia `review`. I testi non fanno mai parte del documento e spariscono quando la riga cambia.

`completion` risponde a `complete`:

```json
{"type":"complete","id":12,"path":"…","before":"int m = maxOf(","after":");\n}\n"}
{"type":"completion","id":12,"text":"first, second"}
```

`before` e `after` sono il testo intorno al cursore: bastano circa cento righe prima e sessanta dopo. Conviene far cambiare di rado la prima riga di `before`, per esempio ogni cinquanta, così il modello rilegge meno testo. `text` ha le righe separate da `\n` ed è vuoto se non c'è nulla da proporre. Una nuova richiesta annulla la precedente, che può restare senza risposta. L'editor mostra il testo solo se il documento e il cursore sono ancora quelli della richiesta, e lo inserisce solo se l'utente lo accetta.

`applyEdit` arriva solo dopo l'approvazione dell'utente, nella dashboard o con `accept`:

```json
{"type":"applyEdit","id":3,"path":"…","version":41,"startLine":11,"endLine":12,"text":"    delete[] p;\n"}
```

Sostituisce le righe da `startLine` (compresa, base 0) a `endLine` (esclusa). L'editor deve:

1. rifiutare se la versione del documento non è più `version`;
2. applicare la modifica come operazione annullabile, senza salvare il file;
3. inviare il nuovo `buffer`;
4. rispondere con `editResult` entro 10 secondi.

## CLion, Qt Creator e altri editor

Bastano un socket TCP e gli eventi "documento modificato" e "cursore spostato". `extensions/vscode/client.js` è un esempio di client di circa cento righe. Senza un'estensione HelpCoderCpp osserva comunque i file salvati nel progetto.
