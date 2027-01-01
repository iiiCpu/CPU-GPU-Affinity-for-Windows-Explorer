# Estensione di affinità di CPU e GPU per Windows Explorer

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Versione 1.0.0**

DeviceAffinity è un'estensione della shell Windows per singolo utente (estensione della scheda delle proprietà) che aggiunge la scheda **Affinità del dispositivo** alla finestra Proprietà per file eseguibili e collegamenti. Per ogni applicazione, è possibile:

- selezionare le CPU logiche su cui l'applicazione può essere eseguita (affinità CPU);
- impostare un numero massimo di thread del processo (limitazione dei thread);
- scegliere un processore grafico (GPU) preferito per il rendering.

L'estensione offre anche il comando opzionale del menu contestuale **Esegui con affinità del dispositivo** per file `.exe` e collegamenti. Un agente in background può applicare automaticamente l'affinità CPU salvata ai nuovi processi.

Tutto funziona **per singolo utente**, senza diritti di amministratore: i file vengono installati nel profilo utente e la registrazione viene scritta in `HKEY_CURRENT_USER\Software\Classes`.

## Schermate

![Pagina delle proprietà DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Funzionalità e disponibilità

La scheda e le singole sezioni vengono visualizzate solo quando il sistema operativo e l'hardware supportano la funzionalità:

| Funzionalità | Requisiti |
|---|---|
| Affinità CPU (`cpuAffinity`) | Windows 7 (6.1) o successivo **e** più di un processore logico |
| Limitazione dei thread (`threadLimit`) | Supporto per l'affinità CPU, architettura di processo x86/x64 (non ARM/ARM64), **e** opzione del programma di installazione `-ThreadLimit` (alias `-EnableThreadLimit`) abilitata |
| Preferenza GPU (`gpuPreference`) | Windows 10 1803 (10.0.17134) o successivo **e** almeno due GPU hardware |
| GPU specifica (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) o successivo e opzione `SpecificGPUOptionApplicable` consentita |

- Se non è disponibile alcuna funzionalità, la scheda non viene aggiunta affatto a Proprietà.
- Le sezioni non disponibili sono nascoste e le sezioni rimanenti si spostano verso l'alto; il piè di pagina descrive solo le impostazioni disponibili.
- Le GPU hardware sono elencate tramite DXGI (`CreateDXGIFactory1`/`EnumAdapters1`). Gli adattatori software, come Microsoft Basic Render Driver, sono esclusi. Le scelte della GPU specifica sono deduplicate tramite `VendorId&DeviceId&SubSysId`.
- `SpecificGPUOptionApplicable` viene letto come `REG_DWORD` da `HKLM\Software\Microsoft\DirectX\GraphicsSettings`, quindi da `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. Se nessuno dei due valori esiste, l'opzione è considerata consentita, subordinatamente alla soglia della build 22621.
- La sezione della limitazione dei thread è **disabilitata per impostazione predefinita**. Il verbo del menu contestuale `DeviceAffinityLaunch` è registrato per `exefile` e `lnkfile` solo quando l'opzione del programma di installazione è abilitata. Il programma di avvio rispetta anche questa opzione salvata, quindi una precedente limitazione dei thread salvata viene ignorata mentre è disabilitata.

## Componenti

| Componente | Scopo |
|---|---|
| `DeviceAffinityShell.dll` | Server COM dell'estensione shell (`IShellExtInit` + `IShellPropSheetExt`) che fornisce la scheda Affinità del dispositivo |
| `DeviceAffinityLauncher.exe` | Programma di avvio x64 per destinazioni `.exe`/`.lnk`, che applica l'affinità CPU e, quando abilitata, la limitazione dei thread (inclusa la limitazione basata su hook) |
| `DeviceAffinityLauncher32.exe` | Programma di avvio a 32 bit; il programma x64 delega le destinazioni x86 con limitazione dei thread a questo eseguibile |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | DLL hook x64/x86 che usano un hook inline di `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | Agente in background x64 che applica l'affinità CPU salvata ai nuovi processi |
| `DeviceAffinityPagePreview.exe` | Anteprima autonoma della pagina delle proprietà senza Explorer; `--cpu-demo` è disponibile solo in Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Utility ausiliarie per test di integrazione (solo Debug) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Test unitari principali e test di verifica della shell (solo Debug) |

## Avvio rapido

Le istruzioni per compilazione, installazione, disinstallazione e test si trovano in **[BUILDING.md](BUILDING.md)**.
Per un singolo programma di installazione x86 autonomo che offre installazione o disinstallazione per singolo utente con finestre di conferma, compilare `artifacts\DeviceAffinitySetup.exe` usando
`scripts\build-standalone.ps1` come descritto in quel documento. Non sono richiesti diritti di amministratore.

Dopo l'installazione, aprire la finestra Proprietà di un file `.exe` o di un collegamento a uno e selezionare **Affinità del dispositivo**. La pagina ha le dimensioni standard di una pagina delle proprietà di file (356×447 px a 96 DPI; 203×238 DLU), quindi l'aggiunta della scheda non aumenta le dimensioni della finestra Proprietà.

## Utilizzo

### Scheda Affinità del dispositivo

1. **Affinità CPU**
   - Ogni pacchetto di processore fisico è mostrato come un blocco separato con una casella di gruppo e un'etichetta `CPU0`, `CPU1`, … . Su una macchina con un solo pacchetto, tutti i processori logici appartengono a `CPU0`.
   - I processori logici sono mostrati come riquadri con caselle di controllo senza etichette di testo. Gli identificatori `CPU<N>`, `P<N>`/`E<N>` e `T<M>`, insieme ai numeri reali dei processori logici di Windows, sono disponibili nei suggerimenti.
   - I core sono raggruppati per classe di efficienza: i core di prestazioni (P) usano un bordo rosso attenuato e i core di efficienza (E) un bordo verde attenuato. Senza core ibridi, viene mostrato solo il gruppo P.
   - I thread SMT in un core sono mostrati come una coppia verticale. La casella di gruppo passa attraverso tutti i thread, i thread dispari, i thread pari e nessuno per i core P con SMT; per gli altri gruppi semplicemente seleziona o deseleziona il gruppo.
   - Le caselle dei thread individuali e le caselle dei processori/gruppi supportano la navigazione da tastiera (tasti freccia e Spazio).
   - Il layout si adatta alla larghezza disponibile, privilegiando righe simmetriche. Quando il contenuto non entra in verticale, sono disponibili una barra di scorrimento verticale e la rotella del mouse.
   - Selezionare tutti i processori significa nessuna restrizione di affinità. Deselezionare tutti i processori viene rifiutato all'applicazione della pagina; selezionare almeno un processore.

2. **Limitazione dei thread di processo** (solo se abilitata durante l'installazione)
   - Inserire un valore da 1 a 4096. Un campo vuoto o `0` significa nessuna limitazione.
   - I valori non validi e i valori superiori a 4096 sono rifiutati con un messaggio di errore.
   - La limitazione si applica solo quando il processo è avviato attraverso `DeviceAffinityLauncher.exe`, incluso il comando opzionale del menu contestuale.

3. **Processore grafico preferito**
   - Le scelte includono **Predefinito (Windows decide)**, **Risparmio energetico**, **Prestazioni elevate** e, sui sistemi supportati, nomi di adattatori specifici.
   - Se un adattatore specifico salvato non è più presente, è selezionato **Predefinito**.

Il piè di pagina spiega quando si applicano le impostazioni. Con l'agente in esecuzione, i nuovi processi ricevono automaticamente l'affinità CPU e la limitazione dei thread si applica solo tramite il programma di avvio/il menu contestuale. Senza l'agente, le impostazioni devono essere applicate avviando attraverso il programma di avvio. Le preferenze GPU sono applicate da Windows dopo il riavvio dell'applicazione per le applicazioni DirectX.

Le impostazioni sono salvate tramite **OK**/**Applica** usando il meccanismo standard `PSN_APPLY`.

### Menu contestuale e programma di avvio

Quando installato con `-ThreadLimit`, il comando **Esegui con affinità del dispositivo** avvia:

```text
DeviceAffinityLauncher.exe "<target>"
```

Il programma di avvio:

- risolve destinazioni `.lnk`, argomenti, directory di lavoro e comando di visualizzazione tramite `IShellLinkW`/`IPersistFile`;
- legge le impostazioni salvate per il percorso completo dell'eseguibile di destinazione;
- passa argomenti aggiuntivi da riga di comando dopo il percorso della destinazione all'applicazione;
- applica l'affinità CPU immediatamente a un processo sospeso;
- applica la limitazione dei thread solo quando l'opzione del programma di installazione salvata è abilitata.

## Lingue

L'interfaccia usa cataloghi di traduzione; le stringhe sorgente nel codice rimangono in russo. Le lingue supportate sono **inglese, russo, ucraino, tedesco, francese, spagnolo, italiano, portoghese, polacco, olandese, cinese semplificato, giapponese e coreano** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). L'inglese è il fallback.

Ordine di selezione della lingua:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, ecc.; sono accettati codici brevi e nomi di cultura Windows/BCP-47);
2. la lingua dell'interfaccia Windows (`GetUserDefaultUILanguage`);
3. inglese se la lingua non è supportata o una traduzione manca.

Il titolo della scheda, i controlli della pagina, i pulsanti standard della scheda delle proprietà, i suggerimenti CPU, le spiegazioni del piè di pagina, i messaggi di convalida, la guida dell'anteprima e il titolo del menu contestuale hanno traduzioni native. I percorsi dinamici, i nomi dei file, i nomi delle GPU e i nomi dei processori sono conservati. I messaggi tecnici del programma di avvio, del registro di sistema e dell'iniezione DLL usano come fallback il catalogo inglese completo. I log diagnostici conservano i messaggi tecnici originali affinché la DLL hook non dipenda da `user32` all'interno del processo di destinazione.

Il programma di installazione usa lo stesso Win32 LANGID e la stessa sovrascrittura `DEVICE_AFFINITY_LANG`, quindi registra il titolo del menu contestuale nella lingua selezionata. Eseguire di nuovo il programma di installazione dopo aver cambiato la lingua di Windows o la sovrascrittura per aggiornare il titolo registrato. `build.ps1` stampa i propri messaggi ausiliari in inglese.

## Formati del registro di sistema

### Impostazioni dell'applicazione: `HKCU\Software\DeviceAffinity\Applications`

- Nome del valore: il percorso completo del file `.exe`, come restituito dalla canonicalizzazione del percorso.
- Tipo: `REG_SZ`.
- Formato: una sequenza di token `key=value;` con punto e virgola finale:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Significato |
|---|---|
| `v` | Versione del formato; è supportata solo `1`. Qualsiasi altro valore invalida la voce. |
| `affinity` | Affinità CPU come `group:mask` per ogni gruppo di processori. Il gruppo è decimale e la maschera contiene fino a 16 cifre esadecimali (64 bit). Più gruppi sono separati da `;` (durante l'analisi è accettata anche `,`), ad esempio `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Limitazione dei thread, un numero intero da 1 a 4096. `0` o un token assente significa nessuna limitazione. |

Regole:

- Un valore mancante o la mancanza di entrambi i token `affinity` e `threads` significa impostazioni predefinite.
- Il salvataggio delle impostazioni predefinite (tutti i processori selezionati e nessuna limitazione) rimuove il valore.
- I bit per processori logici inesistenti sono scartati; selezionare ogni processore in ogni gruppo è trattato come nessuna restrizione di affinità.
- `threads=0` è trattato come nessuna limitazione.
- Un valore malformato o una versione `v` sconosciuta è trattato come impostazioni predefinite; la pagina e il programma di avvio continuano a funzionare.
- I token sconosciuti sono ignorati.

### Opzioni del programma di installazione: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` abilita la sezione della limitazione dei thread e il verbo del menu contestuale, mentre un valore mancante o `0` li disabilita.
- L'installazione senza `-ThreadLimit` scrive `0` e rimuove un verbo del menu contestuale lasciato da un'installazione precedente.
- La disinstallazione rimuove solo questa opzione del programma di installazione; le impostazioni dell'applicazione e le preferenze GPU sono conservate.

### Preferenza GPU: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

Questa è la chiave ufficiale delle impostazioni grafiche Windows per singolo utente. Il nome del valore è il percorso completo del file `.exe` e il tipo è `REG_SZ`. L'estensione modifica solo i token `GpuPreference` e `SpecificAdapter` e conserva gli altri token (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...`, ecc.) nel loro ordine originale.

| Scelta nell'interfaccia | Valore scritto |
|---|---|
| Predefinito (Windows decide) | Rimuove `GpuPreference` e `SpecificAdapter`; rimuove l'intero valore se non rimane alcun altro token |
| Risparmio energetico | `GpuPreference=1;` |
| Prestazioni elevate | `GpuPreference=2;` |
| GPU specifica | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Un ID di adattatore specifico è formato da `DXGI_ADAPTER_DESC1` come `VendorId:04X&DeviceId:04X&SubSysId:08X` (ad esempio, `1002&164E&00000000`), in maiuscolo. `GpuPreference=1073741824` (`0x40000000`) contrassegna una scelta di adattatore specifico usata da Windows 11 22H2 e successivi. In fase di lettura è supportato anche `GpuPreference=0;` (predefinito).

## Come vengono applicate le impostazioni

### Affinità CPU

**Agente in background** (`DeviceAffinityAgent.exe`):

- si avvia all'accesso dell'utente tramite `HKCU\...\Run` (o manualmente);
- consente un'unica istanza usando il mutex `Local\DeviceAffinityAgent`; esce immediatamente se l'affinità CPU non è disponibile;
- registra i PID esistenti all'avvio e **non modifica mai i processi già in esecuzione**;
- controlla i processi ogni 80 ms (Toolhelp) e, per i nuovi PID, li apre con `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, legge il percorso completo dell'immagine e applica l'affinità salvata se presente;
- usa `SetProcessAffinityMask` quando la selezione è in un solo gruppo di processori e corrisponde al gruppo del processo; altrimenti usa i CPU set (`SetProcessDefaultCpuSets` per il processo e `SetThreadSelectedCpuSets` per i thread esistenti, con i nuovi thread che ereditano il set del processo). I CPU set richiedono Windows 10 2004 o successivo;
- salta silenziosamente i processi a cui non può accedere (di sistema, protetti o elevati); gli errori sono scritti nel log quando la registrazione è abilitata.

**Programma di avvio** (`DeviceAffinityLauncher.exe`):

- applica l'affinità CPU immediatamente a un processo sospeso prima che il suo codice venga eseguito (e al thread principale quando si usano i CPU set), in modo che la restrizione si applichi dal primo istante e non richieda l'agente;
- supporta applicazioni a 32 bit senza delega per l'affinità.

### Limitazione dei thread

Una limitazione dei thread viene applicata solo quando il processo è avviato attraverso il programma di avvio e l'opzione del programma di installazione salvata è abilitata.

1. Il programma di avvio legge le impostazioni della destinazione. Se `threadLimit` è disponibile e è impostata una limitazione, esegue:
   - controllo dell'architettura PE della destinazione;
   - delega delle destinazioni x86 su x64 a `DeviceAffinityLauncher32.exe` con gli stessi argomenti (il programma di avvio a 32 bit e `DeviceAffinityHook32.dll` devono trovarsi accanto a esso);
   - per destinazioni x64 (o un programma di avvio a 32 bit che punta a x86), controllo della corrispondente `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` accanto a sé.
2. La destinazione è creata sospesa (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) con il proprio blocco di ambiente ordinato più `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. L'affinità CPU è applicata al processo sospeso se configurata.
4. Il programma di avvio crea un evento di ready univoco per ogni avvio, `Local\DeviceAffinityHookReady_<GUID>`, passa il nome al processo di destinazione tramite `DEVICE_AFFINITY_HOOK_READY_EVENT` e rifiuta un evento già esistente. Quindi inietta una chiamata a `LoadLibraryW("<hook DLL path>")` usando `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. Il successo richiede sia un codice di ritorno del thread diverso da zero sia l'evento di ready.
5. La DLL hook legge `DEVICE_AFFINITY_THREAD_LIMIT` in `DllMain(PROCESS_ATTACH)`, controlla la limitazione, installa un hook MinHook di `ntdll!NtCreateThreadEx` e segnala la disponibilità solo dopo che l'hook è stato abilitato correttamente.
6. Se l'iniezione, il caricamento della DLL o l'installazione dell'hook fallisce, il programma di avvio termina il processo sospeso e segnala un errore — **l'applicazione non viene eseguita senza la limitazione richiesta**. Se l'hook fallisce all'interno della DLL, la disponibilità non è segnalata e il programma di avvio va in timeout dopo 1.5 secondi.
7. Dopo un'installazione riuscita dell'hook, il thread principale viene ripreso.

L'hook di `NtCreateThreadEx`:

- mantiene un contatore atomico (`InterlockedCompareExchange`), inizialmente 1 per il thread principale;
- riserva uno spazio prima di chiamare la funzione originale; se `counter >= limit`, restituisce `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` segnala l'errore 565);
- rilascia la prenotazione se la chiamata originale fallisce;
- Avvolge la funzione di avvio di ogni nuovo thread e rilascia la prenotazione del contatore in `__finally`, sia su retorno normale sia durante l'unwinding SEH;
- Chiama `DisableThreadLibraryCalls`, perché non sono più necessarie le notifiche di uscita dei thread.

Lo stesso massimo di `4096` è usato dall'interfaccia, dal parser delle impostazioni, dal programma di avvio e dalla DLL hook.

### Preferenza GPU

L'estensione scrive o rimuove solo `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows decide quando applicare la preferenza: al successivo avvio dell'applicazione e solo per applicazioni che usano DirectX/DXGI (impostazioni grafiche Windows). Potrebbe non influenzare OpenGL/Vulkan o altre API e non è applicata immediatamente a un processo già in esecuzione.

## Limitazioni e comportamento noto

- **Limitazione dei thread**: si applica solo ai processi avviati attraverso `DeviceAffinityLauncher.exe` (il menu contestuale opzionale o la riga di comando diretta). L'agente in background non applica limitazioni dei thread.
- È effettuato l'hook solo di `NtCreateThreadEx` all'interno del processo di destinazione. Non sono conteggiati:
  - i thread creati prima del caricamento della DLL hook (ad esempio, thread creati da DLL ausiliarie caricate in precedenza);
  - i thread creati da remoto da un altro processo (ad esempio, `CreateRemoteThread` esterno) o tramite altri meccanismi (alcuni thread di sistema e di pool creati dal kernel);
  - i thread creati aggirando `ntdll!NtCreateThreadEx` (ad esempio, chiamate di sistema dirette).
- Mentre il processo è sospeso prima dell'installazione dell'hook, l'applicazione non può creare nuovi thread perché il thread principale non è in esecuzione.
- **Applicazioni protette e anti-cheat**, processi avviati come amministratore quando il programma di avvio non è elevato e applicazioni che bloccano `CreateRemoteThread` o DLL di terze parti non possono ricevere una limitazione dei thread. Il programma di avvio segnala un errore e non avvia l'applicazione. L'agente non può applicare l'affinità ai processi a cui non può accedere.
- **ARM64/ARM**: le limitazioni dei thread non sono supportate e sono nascoste (le DLL hook sono compilate solo per x86/x64). L'affinità CPU e le impostazioni GPU potrebbero essere ancora visualizzate secondo le regole generali, ma non viene iniettato alcun hook.
- **Ritardo dell'agente**: i nuovi processi sono controllati ogni 80 ms. I processi di breve durata potrebbero terminare o essere eseguiti prima che la maschera sia applicata; l'agente non limita i nuovi thread in un processo già esistente (l'impostazione è un'affinità dei processi). La riutilizzazione del PID tra le snapshot è teoricamente possibile (l'agente potrebbe scambiare un nuovo processo per un PID noto e saltarlo; la finestra pratica è piccola).
- **Più gruppi di processori**: l'affinità CPU tra gruppi usa i CPU set (affinità soft, Windows 10 2004+); i sistemi con un solo gruppo (fino a 64 processori logici) usano una maschera hard.
- **GPU**: l'impostazione è destinata alle applicazioni DirectX/DXGI e ha effetto dopo il riavvio dell'applicazione; potrebbe non funzionare per altre API o processi in esecuzione. `SpecificAdapter` richiede Windows 11 22H2+; sui sistemi più vecchi restano disponibili solo Predefinito, Risparmio energetico e Prestazioni elevate.
- **Estensione shell**: la scheda è mostrata solo per un singolo `.exe` o `.lnk` selezionato che punta a un `.exe`. Per un collegamento, la destinazione è risolta quando si aprono Proprietà; se la destinazione non è disponibile, la scheda non viene aggiunta.
- Per i collegamenti, la modalità di visualizzazione della finestra (`ShowCommand`) è letta ma non viene usata dal programma di avvio.
- Le impostazioni si applicano al percorso completo del `.exe`. Rinomare o spostare un file richiede di impostare nuovamente le opzioni; i vecchi valori del registro di sistema restano associati al vecchio percorso.
- Installazione e registrazione sono per singolo utente; altri account devono installare separatamente l'estensione.

## Log e debug

- `DEVICE_AFFINITY_LOG=<file path>` abilita righe diagnostiche (UTF-8) nel file specificato. L'etichetta della riga identifica il componente: `agent`, `launcher`, `hook` o `page`. Impostare la variabile nell'ambiente del processo avviato (agente, programma di avvio, anteprima o Explorer).
- `DEVICE_AFFINITY_NO_UI=1` — in Debug, il programma di avvio non mostra un `MessageBox` in caso di errori (usato dai test); questa variabile di test non è compilata in Release.
- Opzioni del programma di avvio:
  - `--wait` — aspetta l'applicazione e restituisce il suo codice di uscita;
  - `--quiet` — sopprime finestre di errore e output stderr (il codice di errore è comunque restituito);
  - `--help` — mostra la guida.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` apre la pagina in un processo separato. `--cpu-demo` è solo per Debug e sostituisce una topologia CPU sintetica (un processore P+E, due processori CPU0/CPU1 o molti core) per controllare raggruppamento, etichette `CPU<N>` e scorrimento.

## Compilazione, installazione e test

Vedere **[BUILDING.md](BUILDING.md)** per prerequisiti, compilazioni Release e Debug, parametri di installazione/disinstallazione, registrazione del registro di sistema e tutti i comandi di test.

## Struttura del progetto

```text
CMakeLists.txt              configurazione di compilazione x64/x86 e versione 1.0.0
VERSION                     versione corrente (1.0.0)
build.ps1                   compilazione; test e probe sono solo Debug
install.ps1                 installazione/rimozione per singolo utente
scripts/integration-test.ps1 test di integrazione
scripts/build-standalone.ps1 compila il programma di installazione SFX x86 autonomo
scripts/standalone-*         opzione incorporata e programma di avvio PowerShell nativo
dist/                       binari pronti (creati da build.ps1)
artifacts/                  output SFX autonomo (DeviceAffinitySetup.exe)
docs/screenshots/           schermate delle pagine delle proprietà
src/
  common/                   errori, console, log, registro di sistema, stringhe, ambiente, tipi
  core/                     topologia CPU, GPU/DXGI, preferenze GPU, impostazioni,
                            affinità dei processi, controllo delle funzionalità
  hook/                     HookMain.cpp — DLL hook NtCreateThreadEx
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — programma di avvio e analisi dei collegamenti
  agent/                    AgentMain.cpp — agente in background
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — host autonomo di anteprima della pagina
  probe/                    ProbeMain.cpp — sonda di test (solo Debug)
tests/
  TestMain.cpp              test unitari principali
  ShellSmokeTests.cpp       test di verifica del server COM e della pagina delle proprietà
third_party/minhook/        copia locale di MinHook (BSD-2-Clause)
third_party/7zip/           host SFX x86 di 7-Zip e avviso di pubblico dominio
```

## Componenti di terze parti

- [MinHook](https://github.com/TsudaKageyu/minhook) — libreria di hook delle funzioni, licenza BSD-2-Clause (vedere `third_party/minhook/LICENSE.txt`). Usata solo nelle DLL hook.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — host autoestraente x86 `7zSD.sfx` per il programma di installazione autonomo opzionale, rilasciato nel pubblico dominio da Igor Pavlov. Il manifest `asInvoker` e gli script di DeviceAffinity sono separati; vedere `third_party/7zip/`.

## Licenza e attribuzione

DeviceAffinity è distribuito con la **licenza MIT**; vedere [LICENSE](LICENSE).

Il codice del progetto è stato generato con **DeepSeek V4.1 Flash 1214** e **NemoChonk Nano 95B**. Vedere [NOTICE.md](NOTICE.md) per attribuzioni e avvisi di terze parti.
