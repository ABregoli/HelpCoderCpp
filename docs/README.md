# Documentazione di HelpCoderCpp

## Per chi usa il programma

| Pagina | Contenuto |
| --- | --- |
| [Guida all'uso](GUIDA.md) | Installazione, modello AI, dashboard, suggerimenti, modifiche, editor, apprendimento |
| [Impostazioni](IMPOSTAZIONI.md) | Ogni opzione con valori predefiniti e limiti, file JSON |
| [Regole di analisi](REGOLE.md) | Problemi riconosciuti senza modello AI, con gravità e soglie |
| [Soluzione dei problemi](PROBLEMI.md) | Messaggi di errore e che cosa fare |

## Per chi sviluppa

| Pagina | Contenuto |
| --- | --- |
| [Sviluppo](SVILUPPO.md) | Compilazione, opzioni CMake, test, integrazione continua, come aggiungere regole e impostazioni |
| [Architettura](ARCHITETTURA.md) | Moduli, percorso di una modifica, thread, scelte progettuali |
| [Dati](DATI.md) | Cartelle, schema SQLite, dataset per il fine-tuning |
| [Protocollo per gli editor](PROTOCOLLO_EDITOR.md) | Messaggi scambiati con le estensioni |

## Che cosa non è ancora stato provato

La compilazione con Visual Studio 2022, i test e l'avvio del programma installato vengono verificati su Windows a ogni pubblicazione. Restano da provare:

- un modello AI vero su Windows (su Linux è stato provato Qwen2.5-Coder 1.5B, solo con il processore);
- una scheda grafica reale: il supporto Vulkan è stato provato con un driver software;
- modelli da 7B in su;
- le API esterne con una chiave vera, e clusterAI: le prove usano un server simulato;
- l'estensione nel lavoro quotidiano con Visual Studio 2022: finora l'ha usata solo una prova automatica, in un Visual Studio vero.
