# CPU- und GPU-Affinity-Erweiterung für den Windows Explorer

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Version 1.0.0**

DeviceAffinity ist eine benutzerspezifische Erweiterung der Windows-Shell (Property-Sheet-Erweiterung), die den Eigenschaften-Fenstern für ausführbare Dateien und Verknüpfungen eine Registerkarte **Geräteaffinität** hinzufügt. Für jede Anwendung können Sie:

- die logischen CPUs auswählen, auf denen die Anwendung ausgeführt werden darf (CPU-Affinität);
- die maximale Anzahl von Prozess-Threads festlegen (Thread-Limit);
- einen bevorzugten Grafikprozessor (GPU) für das Rendern auswählen.

Die Erweiterung stellt außerdem den optionalen Kontextmenübefehl **Mit Geräteaffinität ausführen** für `.exe`-Dateien und Verknüpfungen bereit. Ein Hintergrundagent kann gespeicherte CPU-Affinität automatisch auf neue Prozesse anwenden.

Alles funktioniert **benutzerspezifisch**, ohne Administratorrechte: Die Dateien werden im Benutzerprofil installiert, und die Registrierung erfolgt unter `HKEY_CURRENT_USER\Software\Classes`.

## Screenshots

![Eigenschaftenseite von DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Funktionen und Verfügbarkeit

Die Registerkarte und ihre einzelnen Abschnitte werden nur angezeigt, wenn das Betriebssystem und die Hardware die Funktion unterstützen:

| Funktion | Anforderungen |
|---|---|
| CPU-Affinität (`cpuAffinity`) | Windows 7 (6.1) oder neuer **und** mehr als ein logischer Prozessor |
| Thread-Limit (`threadLimit`) | CPU-Affinitätsunterstützung, eine x86/x64-Prozessarchitektur (nicht ARM/ARM64), **und** die Installationsoption `-ThreadLimit` (Alias `-EnableThreadLimit`) aktiviert |
| GPU-Präferenz (`gpuPreference`) | Windows 10 1803 (10.0.17134) oder neuer **und** mindestens zwei Hardware-GPUs |
| Spezifische GPU (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) oder neuer und die Option `SpecificGPUOptionApplicable` erlaubt |

- Wenn keine Funktion verfügbar ist, wird die Registerkarte nicht zum Eigenschaften-Fenster hinzugefügt.
- Nicht verfügbare Abschnitte werden ausgeblendet, und die verbleibenden Abschnitte rücken nach oben; die Fußzeile beschreibt nur verfügbare Einstellungen.
- Hardware-GPUs werden über DXGI (`CreateDXGIFactory1`/`EnumAdapters1`) aufgezählt. Software-Adapter wie Microsoft Basic Render Driver werden ausgeschlossen. Die Auswahl einer spezifischen GPU wird anhand von `VendorId&DeviceId&SubSysId` dedupliziert.
- `SpecificGPUOptionApplicable` wird als `REG_DWORD` aus `HKLM\Software\Microsoft\DirectX\GraphicsSettings` und anschließend aus `HKCU\Software\Microsoft\DirectX\GraphicsSettings` gelesen. Wenn keiner dieser Werte vorhanden ist, gilt die Option als erlaubt, vorbehaltlich der Build-Schwelle 22621.
- Der Abschnitt für das Thread-Limit ist **standardmäßig deaktiviert**. Das Kontextmenü-Verb `DeviceAffinityLaunch` wird für `exefile` und `lnkfile` nur registriert, wenn die Installationsoption aktiviert ist. Auch der Launcher berücksichtigt diese gespeicherte Option, sodass ein zuvor gespeichertes Thread-Limit ignoriert wird, während es deaktiviert ist.

## Komponenten

| Komponente | Zweck |
|---|---|
| `DeviceAffinityShell.dll` | COM-Shell-Extension-Server (`IShellExtInit` + `IShellPropSheetExt`), der die Registerkarte Geräteaffinität bereitstellt |
| `DeviceAffinityLauncher.exe` | x64-Launcher für `.exe`/`.lnk`-Ziele, der CPU-Affinität und bei Aktivierung das Thread-Limit anwendet (einschließlich hookbasierter Begrenzung) |
| `DeviceAffinityLauncher32.exe` | 32-Bit-Launcher; der x64-Launcher delegiert x86-Ziele mit Thread-Limit an diese Datei |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | x64/x86-Hook-DLLs mit einem Inline-Hook von `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | x64-Hintergrundagent, der gespeicherte CPU-Affinität auf neue Prozesse anwendet |
| `DeviceAffinityPagePreview.exe` | Eigenständige Vorschau der Eigenschaftenseite ohne Explorer; `--cpu-demo` ist nur in Debug verfügbar |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Hilfsprogramme für Integrationstests (nur Debug) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Kern-Unit-Tests und Shell-Smoke-Tests (nur Debug) |

## Schnellstart

Anweisungen zum Erstellen, Installieren, Deinstallieren und Testen finden Sie in **[BUILDING.md](BUILDING.md)**.
Für einen einzelnen eigenständigen x86-Installer, der eine benutzerspezifische Installation oder Deinstallation mit
Bestätigungsdialogen anbietet, erstellen Sie `artifacts\DeviceAffinitySetup.exe` mit
`scripts\build-standalone.ps1`, wie dort beschrieben. Administratorrechte sind nicht erforderlich.

Öffnen Sie nach der Installation das Eigenschaften-Fenster einer `.exe`-Datei oder einer Verknüpfung auf eine solche Datei und wählen Sie **Geräteaffinität**. Die Seite hat die Standardgröße einer Datei-Eigenschaftenseite (356×447 px bei 96 DPI; 203×238 DLU), sodass das Hinzufügen der Registerkarte das Eigenschaften-Fenster nicht vergrößert.

## Verwendung

### Registerkarte Geräteaffinität

1. **CPU-Affinität**
   - Jedes physische Prozessorpaket wird als separater Block mit einem Kontrollkästchen für die Gruppe und einer Bezeichnung `CPU0`, `CPU1`, … angezeigt. Auf einem Rechner mit einem einzigen Paket gehören alle logischen Prozessoren zu `CPU0`.
   - Logische Prozessoren werden als Kontrollkästchen-Kacheln ohne Textbezeichnungen angezeigt. Die Bezeichner `CPU<N>`, `P<N>`/`E<N>` und `T<M>` sowie die tatsächlichen Windows-Nummern der logischen Prozessoren sind in Tooltips verfügbar.
   - Kerne werden nach Effizienzklasse gruppiert: Leistungskerne (P) verwenden einen zurückhaltend roten Rahmen und Effizienkerne (E) einen zurückhaltend grünen Rahmen. Ohne Hybridkerne wird nur die P-Gruppe angezeigt.
   - SMT-Threads in einem Kern werden als vertikales Paar angezeigt. Das Gruppen-Kontrollkästchen durchläuft bei P-Kernen mit SMT alle Threads, ungerade Threads, gerade Threads und keine Threads; bei anderen Gruppen wählt es die Gruppe einfach aus oder hebt die Auswahl auf.
   - Einzelne Thread-Kontrollkästchen und die Prozessor-/Gruppen-Kontrollkästchen unterstützen die Tastaturnavigation (Pfeiltasten und Leertaste).
   - Das Layout passt sich der verfügbaren Breite an und bevorzugt symmetrische Zeilen. Eine vertikale Bildlaufleiste und das Mausrad sind verfügbar, wenn der Inhalt nicht vertikal passt.
   - Die Auswahl aller Prozessoren bedeutet keine Affinitätsbeschränkung. Das Aufheben der Auswahl aller Prozessoren wird beim Übernehmen der Seite abgelehnt; wählen Sie mindestens einen Prozessor aus.
2. **Prozess-Thread-Limit** (nur wenn bei der Installation aktiviert)
   - Geben Sie einen Wert von 1 bis 4096 ein. Ein leeres Feld oder `0` bedeutet keine Begrenzung.
   - Ungültige Werte und Werte über 4096 werden mit einer Fehlermeldung abgelehnt.
   - Das Limit gilt nur, wenn der Prozess über `DeviceAffinityLauncher.exe` gestartet wird, einschließlich des optionalen Kontextmenübefehls.
3. **Bevorzugter Grafikprozessor**
   - Die Auswahl umfasst **Standard (Windows entscheidet)**, **Energiesparen**, **Hohe Leistung** und auf unterstützten Systemen konkrete Adapterbezeichnungen.
   - Wenn ein gespeicherter spezifischer Adapter nicht mehr vorhanden ist, wird **Standard** ausgewählt.

Die Fußzeile erläutert, wann die Einstellungen angewendet werden. Bei laufendem Agent erhalten neue Prozesse automatisch CPU-Affinität, und das Thread-Limit gilt nur über den Launcher/das Kontextmenü. Ohne Agent müssen die Einstellungen durch einen Start über den Launcher angewendet werden. GPU-Präferenzen werden von Windows nach einem Neustart der Anwendung für DirectX-Anwendungen angewendet.

Einstellungen werden über **OK**/**Übernehmen** mit dem standardmäßigen `PSN_APPLY`-Mechanismus gespeichert.

### Kontextmenü und Launcher

Bei einer Installation mit `-ThreadLimit` startet der Befehl **Mit Geräteaffinität ausführen**:

```text
DeviceAffinityLauncher.exe "<target>"
```

Der Launcher:

- löst `.lnk`-Ziele, Argumente, Arbeitsverzeichnis und Anzeigekommando über `IShellLinkW`/`IPersistFile` auf;
- liest die gespeicherten Einstellungen für den vollständigen ausführbaren Pfad des Ziels;
- übergibt zusätzliche Kommandozeilenargumente nach dem Zielpfad an die Anwendung;
- wendet CPU-Affinität sofort auf einen ausgesetzten Prozess an;
- wendet das Thread-Limit nur an, wenn die gespeicherte Installationsoption aktiviert ist.

## Sprachen

Die Benutzeroberfläche verwendet Übersetzungskataloge; die Quelltexte im Code bleiben auf Russisch. Unterstützte Sprachen sind **Englisch, Russisch, Ukrainisch, Deutsch, Französisch, Spanisch, Italienisch, Portugiesisch, Polnisch, Niederländisch, vereinfachtes Chinesisch, Japanisch und Koreanisch** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). Englisch ist der Fallback.

Reihenfolge der Sprachauswahl:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE` usw.; kurze Codes und Windows-/BCP-47-Kulturnamen werden akzeptiert);
2. die Windows-Benutzeroberflächensprache (`GetUserDefaultUILanguage`);
3. Englisch, wenn die Sprache nicht unterstützt wird oder eine Übersetzung fehlt.

Der Titel der Registerkarte, die Seitensteuerelemente, die standardmäßigen Eigenschaftsblatt-Schaltflächen, CPU-Tooltips, Fußzeilenerklärungen, Validierungsmeldungen, die Vorschauhilfe und der Titel des Kontextmenüs haben native Übersetzungen. Dynamische Pfade, Dateinamen, GPU-Namen und Prozessornamen bleiben erhalten. Technische Launcher-, Registrierungs- und DLL-Injection-Meldungen verwenden den vollständigen englischen Katalog als Fallback. Diagnosemeldungen behalten die ursprünglichen technischen Meldungen bei, damit die Hook-DLL im Zielprozess nicht von `user32` abhängt.

Der Installer verwendet dieselbe Win32-LANGID und dieselbe Überschreibung `DEVICE_AFFINITY_LANG` und registriert daher den Titel des Kontextmenüs in der ausgewählten Sprache. Starten Sie den Installer nach einer Änderung der Windows-Sprache oder der Überschreibung erneut, um den registrierten Titel zu aktualisieren. `build.ps1` gibt seine Hilfsmeldungen auf Englisch aus.

## Registrierungsformate

### Anwendungseinstellungen: `HKCU\Software\DeviceAffinity\Applications`

- Wertname: der vollständige Pfad zur `.exe`-Datei, wie durch die Pfadkanonisierung zurückgegeben.
- Typ: `REG_SZ`.
- Format: eine Folge von `key=value;`-Token mit abschließendem Semikolon:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Bedeutung |
|---|---|
| `v` | Formatversion; nur `1` wird unterstützt. Jeder andere Wert macht den Eintrag ungültig. |
| `affinity` | CPU-Affinität als `group:mask` für jede Prozessorgruppe. Die Gruppe ist dezimal, und die Maske enthält bis zu 16 hexadezimale Ziffern (64 Bits). Mehrere Gruppen werden durch `;` getrennt (beim Parsen wird auch `,` akzeptiert), beispielsweise `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Thread-Limit, eine Ganzzahl von 1 bis 4096. `0` oder ein fehlendes Token bedeutet keine Begrenzung. |

Regeln:

- Ein fehlender Wert oder das Fehlen der Token `affinity` und `threads` bedeutet Standardeinstellungen.
- Das Speichern von Standardeinstellungen (alle Prozessoren ausgewählt und kein Limit) entfernt den Wert.
- Bits für nicht vorhandene logische Prozessoren werden verworfen; die Auswahl jedes Prozessors in jeder Gruppe wird als keine Affinitätsbeschränkung behandelt.
- `threads=0` wird als keine Begrenzung behandelt.
- Ein fehlerhafter Wert oder eine unbekannte `v`-Version wird als Standardeinstellungen behandelt; die Seite und der Launcher funktionieren weiter.
- Unbekannte Token werden ignoriert.

### Installationsoptionen: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` aktiviert den Abschnitt für das Thread-Limit und das Kontextmenü-Verb, ein fehlender Wert oder `0` deaktiviert sie.
- Die Installation ohne `-ThreadLimit` schreibt `0` und entfernt ein Kontextmenü-Verb, das von einer früheren Installation stammt.
- Die Deinstallation entfernt nur diese Installationsoption; Anwendungseinstellungen und GPU-Präferenzen bleiben erhalten.

### GPU-Präferenz: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

Dies ist der offizielle benutzerspezifische Registrierungsschlüssel für die Windows-Grafikeinstellungen. Der Wertname ist der vollständige Pfad zur `.exe`-Datei, und der Typ ist `REG_SZ`. Die Erweiterung ändert nur die Token `GpuPreference` und `SpecificAdapter` und erhält andere Token (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...` usw.) in ihrer ursprünglichen Reihenfolge.

| UI-Option | Geschriebener Wert |
|---|---|
| Standard (Windows entscheidet) | Entfernt `GpuPreference` und `SpecificAdapter`; entfernt den gesamten Wert, wenn keine anderen Token übrig bleiben |
| Energiesparen | `GpuPreference=1;` |
| Hohe Leistung | `GpuPreference=2;` |
| Spezifische GPU | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Eine Adapter-ID für eine spezifische GPU wird aus `DXGI_ADAPTER_DESC1` als `VendorId:04X&DeviceId:04X&SubSysId:08X` gebildet (beispielsweise `1002&164E&00000000`), in Großbuchstaben. `GpuPreference=1073741824` (`0x40000000`) kennzeichnet eine Auswahl eines spezifischen Adapters, die von Windows 11 22H2 und neuer verwendet wird. Beim Lesen wird auch `GpuPreference=0;` (Standard) unterstützt.

## Wie Einstellungen angewendet werden

### CPU-Affinität

**Hintergrundagent** (`DeviceAffinityAgent.exe`):

- startet bei der Benutzeranmeldung über `HKCU\...\Run` (oder manuell);
- erlaubt nur eine Instanz mithilfe des Mutex `Local\DeviceAffinityAgent`; beendet sich sofort, wenn CPU-Affinität nicht verfügbar ist;
- zeichnet vorhandene PIDs beim Start auf und **ändert niemals bereits laufende Prozesse**;
- prüft Prozesse alle 80 ms (Toolhelp) und öffnet für neue PIDs diese mit `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, liest den vollständigen Image-Pfad und wendet gespeicherte Affinität an, falls vorhanden;
- verwendet `SetProcessAffinityMask`, wenn die Auswahl in einer Prozessorgruppe liegt und zur Prozessgruppe passt; andernfalls verwendet es CPU Sets (`SetProcessDefaultCpuSets` für den Prozess und `SetThreadSelectedCpuSets` für vorhandene Threads, wobei neue Threads den Prozess-Set erben). CPU Sets erfordern Windows 10 2004 oder neuer;
- überspringt Prozesse, auf die er nicht zugreifen kann (System-, geschützte oder erhöhte Prozesse), still; Fehler werden in das Protokoll geschrieben, wenn die Protokollierung aktiviert ist.

**Launcher** (`DeviceAffinityLauncher.exe`):

- wendet CPU-Affinität sofort auf einen ausgesetzten Prozess an, bevor dessen Code läuft (und auf den Hauptthread, wenn CPU Sets verwendet werden), sodass die Beschränkung vom ersten Moment an gilt und der Agent nicht erforderlich ist;
- unterstützt 32-Bit-Anwendungen ohne Delegierung für die Affinität.

### Thread-Limit

Ein Thread-Limit wird nur angewendet, wenn der Prozess über den Launcher gestartet wird und die gespeicherte Installationsoption aktiviert ist.

1. Der Launcher liest die Ziel-Einstellungen. Wenn `threadLimit` verfügbar ist und ein Limit gesetzt ist, führt er Folgendes aus:
   - prüft die PE-Architektur des Ziels;
   - delegiert x86-Ziele auf x64 an `DeviceAffinityLauncher32.exe` mit denselben Argumenten (der 32-Bit-Launcher und `DeviceAffinityHook32.dll` müssen neben ihm liegen);
   - prüft für x64-Ziele (oder einen 32-Bit-Launcher, der auf x86 abzielt) die entsprechende `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` neben sich.
2. Das Ziel wird im ausgesetzten Zustand erstellt (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) mit einem eigenen sortierten Umgebungsblock plus `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. CPU-Affinität wird auf den ausgesetzten Prozess angewendet, wenn dies konfiguriert ist.
4. Der Launcher erstellt für jeden Start ein eindeutiges Bereitschaftsereignis `Local\DeviceAffinityHookReady_<GUID>`, übergibt dessen Namen über `DEVICE_AFFINITY_HOOK_READY_EVENT` an den Zielprozess und lehnt ein bereits vorhandenes Ereignis ab. Anschließend injiziert er einen Aufruf von `LoadLibraryW("<hook DLL path>")` mithilfe von `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. Erfolg erfordert sowohl einen Rückgabecode des Threads ungleich null als auch das Bereitschaftsereignis.
5. Die Hook-DLL liest `DEVICE_AFFINITY_THREAD_LIMIT` in `DllMain(PROCESS_ATTACH)`, prüft das Limit, installiert einen MinHook-Hook von `ntdll!NtCreateThreadEx` und signalisiert die Bereitschaft erst, nachdem der Hook erfolgreich aktiviert wurde.
6. Wenn die Injection, das DLL-Laden oder die Hook-Installation fehlschlägt, beendet der Launcher den ausgesetzten Prozess und meldet einen Fehler — **die Anwendung läuft nicht ohne das angeforderte Limit**. Wenn der Hook innerhalb der DLL fehlschlägt, wird die Bereitschaft nicht signalisiert, und der Launcher löst nach 1.5 Sekunden ein Timeout aus.
7. Nach erfolgreicher Hook-Installation wird der Hauptthread fortgesetzt.

Der `NtCreateThreadEx`-Hook:

- führt einen atomaren Zähler (`InterlockedCompareExchange`) mit anfänglich 1 für den Hauptthread;
- reserviert vor dem Aufruf der Originalfunktion einen Platz; wenn `counter >= limit`, gibt er `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` meldet Fehler 565) zurück;
- gibt die Reservierung frei, wenn der Originalaufruf fehlschlägt;
- Umhüllt die Startfunktion jedes neuen Threads und gibt die Zählerreservierung in `__finally` frei, sowohl bei normaler Rückkehr als auch bei SEH-Unwinding;
- Ruft `DisableThreadLibraryCalls` auf, da Benachrichtigungen über das Thread-Ende nicht mehr benötigt werden.

Dasselbe Maximum von `4096` wird von der Benutzeroberfläche, dem Einstellungen-Parser, dem Launcher und der Hook-DLL verwendet.

### GPU-Präferenz

Die Erweiterung schreibt oder entfernt nur `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows entscheidet, wann die Präferenz angewendet wird: beim nächsten Start der Anwendung und nur für Anwendungen, die DirectX/DXGI verwenden (Windows-Grafikeinstellungen). Sie kann OpenGL/Vulkan oder andere APIs nicht betreffen und wird nicht sofort auf einen bereits laufenden Prozess angewendet.

## Einschränkungen und bekanntes Verhalten

- **Thread-Limit** gilt nur für Prozesse, die über `DeviceAffinityLauncher.exe` gestartet werden (das optionale Kontextmenü oder die direkte Kommandozeile). Der Hintergrundagent wendet keine Thread-Limits an.
- Es wird nur `NtCreateThreadEx` im Zielprozess gehookt. Nicht gezählt werden:
  - Threads, die vor dem Laden der Hook-DLL erstellt wurden (beispielsweise Threads, die von früher geladenen Hilfs-DLLs erstellt wurden);
  - Threads, die von einem anderen Prozess remote erstellt wurden (beispielsweise externes `CreateRemoteThread`) oder über andere Mechanismen (einige System- und Pool-Threads, die vom Kernel erstellt wurden);
  - Threads, die beim Umgehen von `ntdll!NtCreateThreadEx` erstellt wurden (beispielsweise direkte Systemaufrufe).
- Während der Prozess vor der Hook-Installation ausgesetzt ist, kann die Anwendung keine neuen Threads erstellen, da ihr Hauptthread nicht läuft.
- **Geschützte und Anti-Cheat-Anwendungen**, als Administrator gestartete Prozesse, wenn der Launcher nicht erhöht ist, und Anwendungen, die `CreateRemoteThread` oder Drittanbieter-DLLs blockieren, können kein Thread-Limit erhalten. Der Launcher meldet einen Fehler und startet die Anwendung nicht. Der Agent kann Affinität nicht auf Prozesse anwenden, auf die er nicht zugreifen kann.
- **ARM64/ARM:** Thread-Limits werden nicht unterstützt und ausgeblendet (Hook-DLLs werden nur für x86/x64 erstellt). CPU-Affinität und GPU-Einstellungen können gemäß den allgemeinen Regeln weiterhin angezeigt werden, aber es wird kein Hook injiziert.
- **Agent-Verzögerung:** Neue Prozesse werden alle 80 ms geprüft. Kurzlebige Prozesse können beendet werden oder laufen, bevor die Maske angewendet wird; der Agent begrenzt keine neuen Threads in einem bereits vorhandenen Prozess (die Einstellung ist die Prozessaffinität). PID-Wiederverwendung zwischen Momentaufnahmen ist theoretisch möglich (der Agent kann einen neuen Prozess für eine bekannte PID halten und ihn überspringen; das praktische Zeitfenster ist klein).
- **Mehrere Prozessorgruppen:** CPU-Affinität über Gruppen hinweg verwendet CPU Sets (weiche Affinität, Windows 10 2004+); Systeme mit einer Gruppe (bis zu 64 logische Prozessoren) verwenden eine harte Maske.
- **GPU:** Die Einstellung ist für DirectX/DXGI-Anwendungen gedacht und wird nach einem Neustart der Anwendung wirksam; sie funktioniert möglicherweise nicht für andere APIs oder laufende Prozesse. `SpecificAdapter` erfordert Windows 11 22H2+; auf älteren Systemen bleiben nur Standard, Energiesparen und Hohe Leistung verfügbar.
- **Shell-Erweiterung:** Die Registerkarte wird nur für eine ausgewählte `.exe`- oder `.lnk`-Datei angezeigt, die auf eine `.exe` abzielt. Bei einer Verknüpfung wird das Ziel beim Öffnen der Eigenschaften aufgelöst; wenn das Ziel nicht verfügbar ist, wird die Registerkarte nicht hinzugefügt.
- Bei Verknüpfungen wird der Fenster-Anzeigemodus (`ShowCommand`) gelesen, aber nicht vom Launcher verwendet.
- Einstellungen gelten für den vollständigen `.exe`-Pfad. Das Umbenennen oder Verschieben einer Datei erfordert eine erneute Einstellung der Optionen; alte Registrierungswerte bleiben mit dem alten Pfad verknüpft.
- Installation und Registrierung sind benutzerspezifisch; andere Konten müssen die Erweiterung separat installieren.

## Protokollierung und Debugging

- `DEVICE_AFFINITY_LOG=<file path>` aktiviert diagnostische Zeilen (UTF-8) in der angegebenen Datei. Das Zeilen-Tag identifiziert die Komponente: `agent`, `launcher`, `hook` oder `page`. Setzen Sie die Variable in der Umgebung des gestarteten Prozesses (Agent, Launcher, Vorschau oder Explorer).
- `DEVICE_AFFINITY_NO_UI=1` — in Debug zeigt der Launcher bei Fehlern kein `MessageBox`-Fenster an (wird von Tests verwendet); diese Testvariable wird nicht in Release kompiliert.
- Launcher-Schalter:
  - `--wait` — auf die Anwendung warten und ihren Exit-Code zurückgeben;
  - `--quiet` — Fehlerfenster und stderr-Ausgabe unterdrücken (der Fehlercode wird weiterhin zurückgegeben);
  - `--help` — Hilfe anzeigen.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` öffnet die Seite in einem separaten Prozess. `--cpu-demo` ist nur in Debug verfügbar und ersetzt eine synthetische CPU-Topologie (ein P+E-Prozessor, zwei CPU0/CPU1-Prozessoren oder viele Kerne), um Gruppierung, `CPU<N>`-Bezeichnungen und Bildlauf zu prüfen.

## Erstellen, Installation und Tests

Siehe **[BUILDING.md](BUILDING.md)** für Voraussetzungen, Release- und Debug-Builds, Installations-/Deinstallationsparameter, Eintragung in die Windows-Registrierung und die vollständigen Testbefehle.

## Projektstruktur

```text
CMakeLists.txt              x64/x86-Buildkonfiguration und Version 1.0.0
VERSION                     aktuelle Version (1.0.0)
build.ps1                   Erstellen; Tests und Testprobe nur in Debug
install.ps1                 benutzerspezifische Installation/Entfernung
scripts/integration-test.ps1 Integrationstests
scripts/build-standalone.ps1 eigenständigen x86-SFX-Installer erstellen
scripts/standalone-*         eingebetteter Umschalter und nativer PowerShell-Launcher
dist/                       fertige Binärdateien (durch build.ps1 erstellt)
artifacts/                  eigenständige SFX-Ausgabe (DeviceAffinitySetup.exe)
docs/screenshots/           Screenshots der Eigenschaftenseite
src/
  common/                   Fehler, Konsole, Protokoll, Registrierung, Zeichenfolgen, Umgebung, Typen
  core/                     CPU-Topologie, GPU/DXGI, GPU-Präferenzen, Einstellungen,
                            Prozessaffinität, Fähigkeitsprüfung
  hook/                     HookMain.cpp — Hook-DLL für NtCreateThreadEx
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — Launcher und Verknüpfungsanalyse
  agent/                    AgentMain.cpp — Hintergrundagent
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — eigenständiger Host für die Seitenvorschau
  probe/                    ProbeMain.cpp — Testprobe (nur Debug)
tests/
  TestMain.cpp              Kern-Unit-Tests
  ShellSmokeTests.cpp       COM-Server- und Eigenschaftenseiten-Smoke-Tests
third_party/minhook/        mitgeliefertes MinHook (BSD-2-Clause)
third_party/7zip/           x86-7-Zip-SFX-Host und Hinweis zur Public Domain
```

## Drittanbieter-Komponenten

- [MinHook](https://github.com/TsudaKageyu/minhook) — Bibliothek für Funktions-Hooks, BSD-2-Clause-Lizenz (siehe `third_party/minhook/LICENSE.txt`). Wird nur in den Hook-DLLs verwendet.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — x86-`7zSD.sfx`-Selbstextraktionshost für den optionalen eigenständigen Installer, von Igor Pavlov in die Public Domain gestellt. Das `asInvoker`-Manifest und die Skripte von DeviceAffinity sind separat; siehe `third_party/7zip/`.

## Lizenz und Namensnennung

DeviceAffinity steht unter der **MIT-Lizenz**; siehe [LICENSE](LICENSE).

Der Projektcode wurde mit **DeepSeek V4.1 Flash 1214** und **NemoChonk Nano 95B** erstellt. Weitere Informationen zu den Namensnennungen und Drittanbieterhinweisen finden Sie in [NOTICE.md](NOTICE.md).
