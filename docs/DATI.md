# Dati

## Cartelle

| Percorso | Contenuto |
| --- | --- |
| `%APPDATA%\HelpCoderCpp\settings.json`, `models.json` | [Impostazioni](IMPOSTAZIONI.md#file-json) |
| `%APPDATA%\HelpCoderCpp\helpcoder.db` | Database SQLite. Accanto possono esserci `helpcoder.db-wal` e `helpcoder.db-shm` |
| `%APPDATA%\HelpCoderCpp\backup\` | Copie dei file salvate prima di ogni modifica, divise per progetto |
| `%APPDATA%\HelpCoderCpp\logs\` | Log, con rotazione a 5 MB |
| `%APPDATA%\HelpCoderCpp\editor.json` | Porta e token per gli editor. Non condividerlo |
| `%APPDATA%\HelpCoderCpp\chiavi-api.dat` | Chiavi delle API esterne, cifrate da Windows (DPAPI): le legge solo il tuo account su questo computer |
| `%APPDATA%\HelpCoderCpp\scheda-grafica.prova` | C'è solo durante il caricamento sulla scheda grafica. Se resta, il programma si è chiuso in quel momento |
| `%APPDATA%\HelpCoderCpp\scratch\` | File temporanei di clang-tidy |
| `%LOCALAPPDATA%\HelpCoderCpp\models\` | Modelli scaricati dal programma |

La variabile d'ambiente `HELPCODER_HOME` sposta tutto, modelli compresi, in un'altra cartella.

Le copie in `backup` non vengono eliminate dal programma. Si possono cancellare a mano, ma le modifiche corrispondenti non saranno più ripristinabili.

## Database

Un solo thread, il Database Worker, usa SQLite. Il database è in modalità WAL, con chiavi esterne attive e `secure_delete`, che azzera i dati cancellati.

```mermaid
erDiagram
    projects ||--o{ files : contiene
    projects ||--o{ feedback : riceve
    projects ||--o{ patterns : usa
    projects ||--o{ accepted_changes : registra
    files ||--o{ analyses : ha
    files ||--o{ suggestions : ha
    files ||--o{ file_changes : ha
    files ||--o{ metrics : ha
    files ||--o{ symbols : definisce
    files ||--o{ includes : include
    files ||--o{ calls : chiama
    files ||--o{ chunks : "diviso in"
    suggestions |o--o{ feedback : origina
    suggestions |o--o{ accepted_changes : origina
    feedback ||--o| training_samples : genera
```

| Tabella | Contenuto |
| --- | --- |
| `projects` | Cartella e nome dei progetti aperti |
| `files` | File conosciuti e impronta dell'ultima versione indicizzata |
| `analyses` | Cronologia: tipo di analisi, causa, modello, durata, numero di risultati, esito |
| `suggestions` | Suggerimenti con tutti i campi e lo stato. L'impronta (`fingerprint`) evita di ripetere lo stesso problema |
| `model_configs` | Modelli configurati per ciascun compito |
| `file_changes` | Cronologia delle modifiche, al massimo 500 per file |
| `metrics` | Misure nel tempo, usate dalle [regole predittive](REGOLE.md#predittive) |
| `symbols`, `includes`, `calls` | Indice del codice: definizioni, header inclusi, chiamate |
| `chunks` | Porzioni di codice con il relativo vettore, per la ricerca semantica |
| `feedback` | Riscontri con il contesto in cui sono nati |
| `preferences` | Abitudini di ciascun progetto e momento dell'ultimo azzeramento |
| `patterns` | Stili, librerie e costrutti contati in ogni file |
| `accepted_changes` | Modifiche applicate, impronte prima e dopo, percorso della copia |
| `training_samples` | Esempi ricavati dai riscontri |

**Elimina la memoria** svuota `feedback`, `preferences` e `training_samples`. L'indice del codice, i suggerimenti e le copie restano. Per cancellare tutto elimina la cartella dei dati a programma chiuso.

### Migrazioni

La versione dello schema è in `PRAGMA user_version`; quella attuale è la 3. All'avvio le migrazioni mancanti vengono eseguite in ordine, ciascuna in una transazione. Un database creato da una versione più recente viene rifiutato senza modificarlo.

Per cambiare lo schema aggiungi una voce in fondo a `kMigrations`, in `src/database/migrations.cpp`. Quelle già pubblicate non si modificano.

## Riscontri

| `kind` | Significato | Peso |
| --- | --- | --- |
| `applied` | Modifica applicata | +1,5 |
| `accepted` | Suggerimento accettato | +1 |
| `adopted` | Soluzione proposta scritta a mano | +1 |
| `corrected` | Problema risolto in altro modo | +0,5 |
| `patch_edited` | Modifica applicata e poi ritoccata entro 30 minuti | +0,5 |
| `rejected` | Suggerimento rifiutato | −1 |
| `rolled_back` | Modifica annullata | −1 |
| `intentional` | Modifica voluta, non legata al problema | 0 |
| `completion` | L'utente stava finendo di scrivere | 0 |

Il peso si dimezza ogni 90 giorni.

## Dataset per il fine-tuning

**Apprendimento** › **Esporta dataset…** scrive:

| File | Contenuto |
| --- | --- |
| `train.jsonl`, `valid.jsonl` | Conversazioni nel formato `messages`, per un addestramento supervisionato. Circa un esempio su dieci va nella convalida |
| `preference.jsonl` | Coppie `prompt`, `chosen`, `rejected`, per DPO |
| `manifest.json` | Formato, data e numero di esempi |
| `LEGGIMI.md` | Passaggi per creare un adattatore LoRA e convertirlo in GGUF |

I suggerimenti rifiutati e le modifiche annullate entrano solo in `preference.jsonl`. I file contengono porzioni del tuo codice: trattali come i sorgenti.

HelpCoderCpp prepara i dati ma non esegue l'addestramento. Il motore integrato carica un file GGUF unico: per usare un adattatore LoRA uniscilo prima al modello, oppure avvia `llama-server` con `--lora` e scegli **llama.cpp server già avviato**.
