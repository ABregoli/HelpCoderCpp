# Regole di analisi

Queste 45 regole lavorano sull'albero sintattico, senza modello AI e senza compilare. Si aggiungono a clang-tidy, che segue i [propri controlli](IMPOSTAZIONI.md#file-json), e al modello AI, che può segnalare problemi non elencati qui.

Per non mostrare un gruppo di problemi disattiva la sua categoria in [Impostazioni](IMPOSTAZIONI.md#categorie-ed-esclusioni). Per una sola regola usa **Rifiuta**: dopo circa tre volte [smette di comparire](GUIDA.md#apprendimento), tranne se segnala errori o problemi critici.

## Immediate

Sempre attive, anche durante la digitazione.

| Problema | Categoria | Gravità | Identificatore |
| --- | --- | --- | --- |
| Codice che non è C++ valido | Sintassi | Errore | `syntax-error` |
| Variabile dichiarata e mai usata. Solo tipi semplici: gli altri possono servire per la loro durata | Ridondanza | Info | `unused-variable` |
| Puntatore usato mentre vale `nullptr` | Bug | Critico | `null-dereference` |
| Risultato di `malloc`, `calloc`, `realloc`, `fopen`, `getenv` o `dynamic_cast` usato senza controllo | Bug | Avviso | `unchecked-pointer` |
| Indice costante oltre la dimensione di un array | Memoria | Errore | `out-of-bounds` |
| Ciclo con `<=` fino alla dimensione di un array o contenitore | Memoria | Errore | `off-by-one-loop` |
| Memoria allocata, mai liberata né ceduta ad altri | Memoria | Errore | `memory-leak` |
| `new` e `delete` a mano al posto di uno smart pointer | Memoria | Miglioramento | `raw-new` |
| `new[]` liberato con `delete`, o viceversa | Memoria | Errore | `delete-mismatch` |
| Puntatore usato dopo `delete` | Memoria | Critico | `use-after-delete` |
| Risorsa aperta e mai chiusa | Memoria | Avviso | `resource-leak` |
| `malloc` e simili in codice C++ | Memoria | Miglioramento | `malloc-in-cpp` |
| `=` dentro una condizione, probabilmente al posto di `==` | Bug | Avviso | `assignment-in-condition` |
| Indirizzo o riferimento a una variabile locale restituito al chiamante | Memoria | Critico | `return-local-address` |
| Valore di un tipo senza conversione verso quello della variabile | Bug | Errore | `type-mismatch` |
| Funzione C che non controlla la dimensione del buffer | Sicurezza | Avviso | `unsafe-c-function` |
| Comando di sistema ottenuto da una variabile | Sicurezza | Avviso | `command-execution` |

## Approfondite

Attive con profondità Standard o Approfondita.

| Problema | Categoria | Gravità | Identificatore |
| --- | --- | --- | --- |
| Complessità ciclomatica oltre 15 o annidamento oltre 5 | Architettura | Avviso | `high-complexity` |
| Funzione oltre 80 righe | Architettura | Miglioramento | `long-function` |
| Più di 6 parametri | Architettura | Miglioramento | `too-many-parameters` |
| Più di 25 metodi, più di 20 campi, oppure più di 15 metodi con più di 12 campi | Architettura | Avviso | `god-class` |
| Più di 12 metodi virtuali puri | Architettura | Miglioramento | `fat-interface` |
| Almeno 3 `dynamic_cast` nella stessa funzione | Architettura | Miglioramento | `type-switching` |
| Più di 20 header del progetto inclusi | Architettura | Miglioramento | `too-many-includes` |
| Eccezione catturata per valore | Bug | Avviso | `catch-by-value` |
| Blocco `catch` vuoto | Bug | Avviso | `empty-catch` |
| `throw` dentro un distruttore | Bug | Errore | `throwing-destructor` |
| Thread separato con `detach()` | Concorrenza | Avviso | `thread-detach` |
| `std::thread` locale senza `join()` né `detach()` | Concorrenza | Errore | `thread-not-joined` |
| Variabile modificata da un thread tramite cattura per riferimento, senza lock né `std::atomic` | Concorrenza | Errore | `data-race` |
| `lock()` e `unlock()` chiamati a mano | Concorrenza | Avviso | `manual-lock` |
| Parametro costoso da copiare, mai modificato né spostato | Prestazioni | Miglioramento | `pass-by-value` |
| Copia di ogni elemento in un ciclo | Prestazioni | Miglioramento | `loop-copy` |
| `std::endl` dentro un ciclo | Prestazioni | Miglioramento | `endl-in-loop` |
| Classe con metodi virtuali e distruttore non virtuale. Le classi derivate non vengono segnalate | Memoria | Avviso | `missing-virtual-destructor` |
| Il distruttore libera una risorsa, ma la copia non è definita né vietata | Memoria | Errore | `rule-of-five` |
| Funzione con lo stesso corpo di un'altra, anche in un altro file | Ridondanza | Miglioramento | `duplicate-code` |
| Nome diverso dallo stile del progetto, se quello stile copre almeno l'80% di 12 o più nomi | Convenzioni | Info | `naming-convention` |
| `new` diretto in un progetto con almeno 10 smart pointer, quattro volte più dei `new` | Coerenza | Miglioramento | `inconsistent-ownership` |
| Due sistemi diversi per scrivere messaggi nello stesso file | Coerenza | Info | `mixed-output` |

## Predittive

Attive se è selezionata **Analisi predittiva**. Le prime due confrontano le misure salvate nelle analisi precedenti.

| Problema | Categoria | Gravità | Identificatore |
| --- | --- | --- | --- |
| Funzione la cui complessità sale da almeno tre misure, è cresciuta di metà ed è arrivata ad almeno 9 | Architettura | Miglioramento | `growing-complexity` |
| Classe i cui metodi salgono da almeno tre misure, sono cresciuti del 40% e sono almeno 12 | Architettura | Miglioramento | `growing-class` |
| `return` o `throw` fra `new` e `delete` | Memoria | Avviso | `leak-on-early-exit` |
| `std::find` ripetuto in un ciclo | Ottimizzazione | Miglioramento | `linear-search-in-loop` |
| Primo elemento eliminato dentro un ciclo con `erase(v.begin())` | Ottimizzazione | Miglioramento | `erase-front` |

## Limiti

Le regole vedono quasi sempre un file alla volta e non conoscono i tipi dichiarati altrove: possono sfuggire problemi distribuiti su più file e può comparire qualche falso allarme. Nei casi dubbi molte regole non segnalano nulla.
