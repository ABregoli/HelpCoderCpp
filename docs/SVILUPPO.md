# Sviluppo

- [Compilare](#compilare)
- [Opzioni](#opzioni)
- [Struttura](#struttura)
- [Test](#test)
- [Integrazione continua](#integrazione-continua)
- [Aggiungere una regola](#aggiungere-una-regola)
- [Aggiungere un'impostazione](#aggiungere-unimpostazione)
- [Aggiungere un modello scaricabile](#aggiungere-un-modello-scaricabile)
- [Convenzioni](#convenzioni)

Prima di cambiare i rapporti fra i moduli leggi [Architettura](ARCHITETTURA.md).

## Compilare

Con Visual Studio 2022:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Il programma si trova in `build\Release\HelpCoderCpp.exe`. In alternativa apri la cartella in Visual Studio, che riconosce CMake.

Il codice si compila anche su Linux con GCC o Clang, utile per i sanitizer. L'uso previsto resta Windows: su Linux mancano, per esempio, l'area di notifica e la scelta dell'istanza unica.

```sh
sudo apt install cmake ninja-build g++ libx11-dev libxft-dev libxext-dev libxinerama-dev libxcursor-dev libxrender-dev libxfixes-dev libfontconfig1-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

## Opzioni

| Opzione CMake | Predefinito | Effetto |
| --- | --- | --- |
| `HC_BUILD_TESTS` | `ON` | Compila i test. `aggiorna.bat` li esclude |
| `HC_GPU` | `AUTO` | `AUTO` e `VULKAN` includono il supporto Vulkan, senza installare SDK. `CUDA` richiede il CUDA Toolkit. `OFF` usa solo il processore |
| `HC_SANITIZE` | `OFF` | `address` o `thread`, con GCC e Clang |
| `GGML_NATIVE` | `ON` | Di llama.cpp: ottimizza per il processore che compila. Con `OFF` il programma funziona anche su computer diversi |
| `FETCHCONTENT_SOURCE_DIR_<NOME>` | | Usa sorgenti locali invece di scaricarli |

### Dipendenze

CMake le scarica a versioni fissate con l'identificativo del commit, in `cmake/Dependencies.cmake` e `cmake/Llama.cmake`.

| Libreria | Versione | Uso |
| --- | --- | --- |
| FLTK | 1.4.5 | Interfaccia |
| llama.cpp | b13623 | Modello AI nel processo |
| Vulkan-Headers | 1.4.363.0 | Supporto alla scheda grafica |
| tree-sitter, tree-sitter-cpp | 0.27.3, 0.23.4 | Analisi sintattica |
| SQLite | inclusa in `third_party/sqlite` | Database |
| spdlog | 1.17.0 | Log |
| nlohmann/json | 3.12.0 | JSON |
| cpp-httplib | 0.72.0 | Client HTTP verso i server locali; fuori da Windows anche verso le API esterne, con OpenSSL |
| GoogleTest | 1.18.0 | Test |

Per Vulkan servono anche Shaderc, che llama.cpp scarica e compila da sé, e Python 3. Se Python manca, su Windows CMake ne scarica una copia dentro `build`, usata solo in compilazione. Il driver si cerca all'avvio del modello (`src/ai/vulkan/loader.cpp`): lo stesso eseguibile funziona anche dove Vulkan non c'è.

L'eseguibile usa il runtime C++ statico e non richiede il pacchetto ridistribuibile di Visual C++.

## Struttura

```text
include/<modulo>/   interfacce pubbliche
src/<modulo>/       implementazione
tests/unit          un modulo alla volta
tests/integration   moduli collegati, dashboard, modello reale
tests/performance   progetto di grandi dimensioni
cmake/              dipendenze e moduli
config/             impostazioni iniziali
resources/          icone, temi, stili
extensions/         VS Code e Visual Studio 2022
```

I moduli sono `app`, `core`, `ui`, `ai`, `learning`, `analyzer`, `context`, `monitoring`, `database`, `patch`, `integration` e `utils`. Le dipendenze fra loro sono dichiarate in `cmake/Modules.cmake`.

## Test

I test usano GoogleTest e hanno un'etichetta per tipo:

```sh
ctest --test-dir build -L unit
ctest --test-dir build -L integration
ctest --test-dir build -L performance
ctest --test-dir build -R Rules
```

Con Visual Studio aggiungi `-C Release`. Su Linux `test_dashboard` ha bisogno di un server X, anche virtuale (`xvfb-run`).

I test non richiedono un modello: usano server simulati e un GGUF minuscolo creato al momento. Per provarne uno vero:

| Variabile | Valore |
| --- | --- |
| `HC_LIVE_GGUF` | File da caricare nel programma |
| `HC_LIVE_OLLAMA` o `HC_LIVE_LLAMACPP` | Indirizzo del server |
| `HC_LIVE_API` e `HC_LIVE_API_KEY` | Indirizzo e chiave di un'API esterna. Le richieste possono essere a pagamento |
| `HC_LIVE_MODEL` | Nome del modello sul server |
| `HC_LIVE_BAD_KEY` | Indirizzi separati da `;` che devono rifiutare una chiave inventata. Non serve un account |

```bat
set HC_LIVE_GGUF=C:\modelli\qwen2.5-coder-7b-instruct-q4_k_m.gguf
ctest --test-dir build -C Release -R Live --output-on-failure
```

Senza una scheda grafica il percorso Vulkan si prova con il driver software di Mesa:

```sh
GGML_VK_VISIBLE_DEVICES=0 HC_REQUIRE_GPU=1 VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json build/tests/test_llama
```

Un nuovo file di test si registra in `tests/more_tests.cmake` con `hc_test(nome etichetta librerie…)`. L'estensione per VS Code si prova con `node --test` nella sua cartella. Se è definita `HELPCODER_FILE`, il test si collega al programma in esecuzione.

Per lavorare senza toccare i propri dati imposta `HELPCODER_HOME` su una cartella vuota prima di avviare il programma.

## Integrazione continua

`.github/workflows/windows.yml` parte a ogni push su `main` e a ogni pull request:

- **build**: compila con Visual Studio 2022, esegue i test, prova `aggiorna.bat` e avvia il programma installato;
- **extensions**: prova l'estensione per VS Code.

`.github/workflows/visualstudio.yml` parte quando cambia l'estensione per Visual Studio: la compila, installa il pacchetto e la prova dentro Visual Studio 2022 con tasti veri (`extensions/visualstudio/prova`).

`aggiorna.bat` installa `extensions/visualstudio/HelpCoder.vsix`, che è nel repository perché chi usa il programma non debba avere gli strumenti per compilarlo. Dopo una modifica ai sorgenti aumenta la versione in `source.extension.vsixmanifest` e ricrea il pacchetto con `python extensions/visualstudio/pacchetto/impacchetta.py` (serve .NET SDK).

Dalla pagina di ogni esecuzione riuscita di `windows.yml` si scarica `HelpCoderCpp-windows-x64`, il programma pronto all'uso. Un nuovo push interrompe l'esecuzione precedente dello stesso ramo.

## Aggiungere una regola

1. Aggiungi una voce in `src/analyzer/rule_catalog.cpp` con identificatore, categoria, gravità, livello e testi in italiano e inglese. `{0}`, `{1}`… sono i valori passati dalla regola.
2. Scrivi il controllo in `rules_immediate.cpp` o `rules_deep.cpp`, che contiene anche le regole predittive. Segnala con `r.report(id, nodo, {valori}, sostituzione)`; la sostituzione è facoltativa e crea la modifica applicabile.
3. In `tests/unit/test_rules.cpp` aggiungi un `Case` con un codice da segnalare e uno simile, corretto, da non segnalare.
4. Aggiungi la riga in [Regole di analisi](REGOLE.md).

Nel dubbio la regola non deve segnalare: un falso allarme costa più di una mancata segnalazione.

## Aggiungere un'impostazione

1. Campo e valore predefinito in `include/core/settings.h`.
2. Lettura, limiti e scrittura in `src/core/settings.cpp`.
3. Controllo in `src/ui/settings_window.cpp`.
4. Effetto immediato, se serve, in `AppController::updateSettings`.
5. Valore iniziale in `config/settings.json` o `config/models.json`, test in `tests/unit/test_core.cpp` e riga in [Impostazioni](IMPOSTAZIONI.md).

## Aggiungere un modello scaricabile

L'elenco è `modelCatalog()` in `src/ai/model_download.cpp`. Ogni voce ha pagina di origine, revisione, nome del file, impronta SHA-256 e dimensione in byte. La revisione è un commit e non un ramo, così il file non può cambiare.

Per un altro motore AI vedi [Aggiungere un backend AI](ARCHITETTURA.md#aggiungere-un-backend-ai).

## Convenzioni

- C++20, RAII, `const` dove possibile, nessuna variabile globale modificabile.
- L'interfaccia conosce solo `core` e il calcolo delle differenze. Parla con la logica tramite `IAppActions` e `IAppEvents`.
- Nessuna operazione lenta nel Main Thread: ogni lavoro va in una `WorkerQueue`.
- Le attività lunghe controllano il proprio `std::stop_token`.
- Gli avvisi del compilatore sono severi (`/W4`, `-Wall -Wextra -Wconversion`) e il codice non ne deve produrre.
- Testi per l'utente e commenti in italiano.
- Nessun nuovo accesso alla rete senza una richiesta esplicita dell'utente.
