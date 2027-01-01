# CPU- en GPU-affiniteit-extensie voor Windows Explorer

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Versie 1.0.0**

DeviceAffinity is een shell-extensie per gebruiker voor Windows (een property-sheet-extensie) die een tabblad **Apparaataffiniteit** toevoegt aan het venster Eigenschappen voor uitvoerbare bestanden en snelkoppelingen. Voor elke toepassing kunt u:

- de logische CPU's selecteren waarop de toepassing mag worden uitgevoerd (CPU-affiniteit);
- het maximale aantal procesthreads instellen (threadlimiet);
- een voorkeur voor een grafische processor (GPU) voor rendering kiezen.

De extensie biedt ook het optionele contextmenu-commando **Uitvoeren met apparaataffiniteit** voor `.exe`-bestanden en snelkoppelingen. Een agent op de achtergrond kan opgeslagen CPU-affiniteit automatisch op nieuwe processen toepassen.

Alles werkt **per gebruiker**, zonder beheerdersrechten: bestanden worden in het gebruikersprofiel geïnstalleerd en de registratie wordt onder `HKEY_CURRENT_USER\Software\Classes` geschreven.

## Schermopnamen

![Eigenschappenpagina van DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Functies en beschikbaarheid

Het tabblad en de afzonderlijke secties worden alleen weergegeven wanneer het besturingssysteem en de hardware de functie ondersteunen:

| Functie | Vereisten |
|---|---|
| CPU-affiniteit (`cpuAffinity`) | Windows 7 (6.1) of nieuwer **en** meer dan één logische processor |
| Threadlimiet (`threadLimit`) | CPU-affiniteitsondersteuning, een x86/x64-procesarchitectuur (geen ARM/ARM64), **en** de installatieoptie `-ThreadLimit` (alias `-EnableThreadLimit`) ingeschakeld |
| GPU-voorkeur (`gpuPreference`) | Windows 10 1803 (10.0.17134) of nieuwer **en** ten minste twee hardware-GPU's |
| Specifieke GPU (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) of nieuwer en de optie `SpecificGPUOptionApplicable` toegestaan |

- Als geen functie beschikbaar is, wordt het tabblad helemaal niet aan Eigenschappen toegevoegd.
- Niet-beschikbare secties worden verborgen en de overgebleven secties schuiven omhoog; de voettekst beschrijft alleen beschikbare instellingen.
- Hardware-GPU's worden via DXGI (`CreateDXGIFactory1`/`EnumAdapters1`) opsomd. Softwarematige adapters zoals Microsoft Basic Render Driver zijn uitgesloten. Keuzes voor een specifieke GPU worden gededupliceerd op `VendorId&DeviceId&SubSysId`.
- `SpecificGPUOptionApplicable` wordt als `REG_DWORD` gelezen uit `HKLM\Software\Microsoft\DirectX\GraphicsSettings` en vervolgens uit `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. Als geen van beide waarden bestaat, wordt de optie als toegestaan beschouwd, onder voorbehoud van de builddrempel 22621.
- De sectie voor het threadlimiet is **standaard uitgeschakeld**. Het contextmenu-verb `DeviceAffinityLaunch` wordt voor `exefile` en `lnkfile` alleen geregistreerd wanneer de installatieoptie is ingeschakeld. De launcher respecteert deze opgeslagen optie ook, zodat een eerder opgeslagen threadlimiet wordt genegeerd zolang deze is uitgeschakeld.

## Componenten

| Onderdeel | Doel |
|---|---|
| `DeviceAffinityShell.dll` | COM-shell-extensieserver (`IShellExtInit` + `IShellPropSheetExt`) die het tabblad Apparaataffiniteit biedt |
| `DeviceAffinityLauncher.exe` | x64-launcher voor `.exe`/`.lnk`-doelen, die CPU-affiniteit en, indien ingeschakeld, het threadlimiet toepast (inclusief limiet op basis van hooks) |
| `DeviceAffinityLauncher32.exe` | 32-bits launcher; de x64-launcher delegeert x86-doelen met een threadlimiet aan dit uitvoerbare bestand |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | x64/x86-hook-DLL's met een inline hook van `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | x64-agent op de achtergrond die opgeslagen CPU-affiniteit op nieuwe processen toepast |
| `DeviceAffinityPagePreview.exe` | Zelfstandig voorbeeld van de eigenschappenpagina zonder Explorer; `--cpu-demo` is alleen beschikbaar in Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Hulpprogramma's voor integratietests (alleen in Debug) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Kernunit-tests en shell-smoketests (alleen in Debug) |

## Snel beginnen

Aanwijzingen voor bouwen, installeren, de-installatie en testen staan in **[BUILDING.md](BUILDING.md)**.
Voor één zelfstandig x86-installatieprogramma dat een installatie of de-installatie per gebruiker met
bevestigingsdialogen mogelijk maakt, bouwt u `artifacts\DeviceAffinitySetup.exe` met
`scripts\build-standalone.ps1`, zoals daar beschreven. Beheerdersrechten zijn niet vereist.

Open na de installatie het venster Eigenschappen van een `.exe`-bestand of een snelkoppeling naar een uitvoerbaar bestand en selecteer **Apparaataffiniteit**. De pagina heeft de standaardgrootte van een eigenschappenpagina voor bestanden (356×447 px bij 96 DPI; 203×238 DLU), zodat het toevoegen van het tabblad het venster Eigenschappen niet groter maakt.

## Gebruik

### Tabblad Apparaataffiniteit

1. **CPU-affiniteit**
   - Elk fysiek processorpakket wordt als apart blok weergegeven met een selectievakje voor de groep en een label `CPU0`, `CPU1`, …. Bij een computer met één pakket behoren alle logische processors tot `CPU0`.
   - Logische processors worden weergegeven als selectievakjestegels zonder tekstlabels. De identificaties `CPU<N>`, `P<N>`/`E<N>` en `T<M>`, samen met de echte Windows-nummers van logische processors, zijn beschikbaar in tooltips.
   - Cores worden gegroepeerd op basis van energie-efficiëntie: prestatiecores (P) gebruiken een gedempte rode rand en efficiëntiecores (E) een gedempte groene rand. Zonder hybride cores wordt alleen de P-groep weergegeven.
   - SMT-threads in een core worden als verticaal paar weergegeven. Het selectievakje van de groep doorloopt voor P-cores met SMT alle threads, oneven threads, even threads en geen threads; voor andere groepen selecteert of deselecteert het selectievakje de groep gewoon.
   - Afzonderlijke thread-selectievakjes en processor-/groepselectievakjes ondersteunen toetsenbordnavigatie (pijltjestoetsen en spatiebalk).
   - De indeling past zich aan de beschikbare breedte aan en heeft voorkeur voor symmetrische rijen. Een verticale scrollbalk en het muiswiel zijn beschikbaar wanneer de inhoud niet verticaal past.
   - Alle processors selecteren betekent geen affiniteitsbeperking. Het deselecteren van alle processors wordt bij het toepassen van de pagina geweigerd; selecteer ten minste één processor.
2. **Limiet voor procesthreads** (alleen als dit bij de installatie is ingeschakeld)
   - Voer een waarde van 1 tot 4096 in. Een leeg veld of `0` betekent geen limiet.
   - Ongeldige waarden en waarden boven 4096 worden met een foutmelding geweigerd.
   - Het limiet wordt alleen toegepast wanneer het proces via `DeviceAffinityLauncher.exe` wordt gestart, inclusief het optionele contextmenu-commando.
3. **Voorkeur voor grafische processor**
   - De keuzes omvatten **Standaard (Windows beslist)**, **Energiezuinig**, **Hoge prestaties** en, op ondersteunde systemen, namen van specifieke adapters.
   - Als een opgeslagen specifieke adapter niet meer aanwezig is, wordt **Standaard** geselecteerd.

De voettekst legt uit wanneer instellingen worden toegepast. Als de agent actief is, krijgen nieuwe processen automatisch CPU-affiniteit en geldt het threadlimiet alleen via de launcher/contextmenu. Zonder de agent moeten instellingen worden toegepast door via de launcher te starten. GPU-voorkeuren worden door Windows toegepast nadat DirectX-toepassingen opnieuw zijn gestart.

Instellingen worden via **OK**/**Toepassen** opgeslagen met het standaardmechanisme `PSN_APPLY`.

### Contextmenu en launcher

Bij installatie met `-ThreadLimit` start het commando **Uitvoeren met apparaataffiniteit**:

```text
DeviceAffinityLauncher.exe "<target>"
```

De launcher:

- bepaalt `.lnk`-doelen, argumenten, werkmap en weergavecommando via `IShellLinkW`/`IPersistFile`;
- leest de opgeslagen instellingen voor het volledige uitvoerbare pad van het doel;
- geeft extra opdrachtregelargumenten na het doelpad aan de toepassing door;
- past CPU-affiniteit onmiddellijk toe op een geschorst proces;
- past het threadlimiet alleen toe wanneer de opgeslagen installatieoptie is ingeschakeld.

## Talen

De gebruikersinterface gebruikt vertaalcatalogi; de bronstrings in de code blijven Russisch. Ondersteunde talen zijn **Engels, Russisch, Oekraïens, Duits, Frans, Spaans, Italiaans, Portugees, Pools, Nederlands, vereenvoudigd Chinees, Japans en Koreaans** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). Engels is de fallback.

Volgorde voor taalkeuze:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, enz.; korte codes en Windows-/BCP-47-cultuurnamen worden geaccepteerd);
2. de taal van de Windows-gebruikersinterface (`GetUserDefaultUILanguage`);
3. Engels als de taal niet wordt ondersteund of een vertaling ontbreekt.

De titel van het tabblad, pagina-besturingselementen, standaardknoppen van eigenschappenbladen, CPU-tooltips, uitleg in de voettekst, validatiemeldingen, voorbeeldhulp en de titel van het contextmenu zijn lokaal vertaald. Dynamische paden, bestandsnamen, GPU-namen en namen van processors blijven behouden. Technische launcher-, register- en DLL-injectiemeldingen gebruiken de volledige Engelstalige catalogus als fallback. Diagnostische logboeken behouden de oorspronkelijke technische meldingen, zodat de hook-DLL binnen het doelproces niet van `user32` afhankelijk is.

De installer gebruikt dezelfde Win32-LANGID en dezelfde optie voor het overschrijven van `DEVICE_AFFINITY_LANG` en registreert daarom de titel van het contextmenu in de geselecteerde taal. Voer de installer opnieuw uit na het wijzigen van de Windows-taal of deze optie om de geregistreerde titel bij te werken. `build.ps1` toont de aanvullende meldingen in het Engels.

## Registerformaten

### Toepassingsinstellingen: `HKCU\Software\DeviceAffinity\Applications`

- Naam van de waarde: het volledige pad naar het `.exe`-bestand, zoals geretourneerd door padcanonicalisatie.
- Type: `REG_SZ`.
- Indeling: een reeks `key=value;`-tokens met een puntkomma aan het einde:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Betekenis |
|---|---|
| `v` | Indelingsversie; alleen `1` wordt ondersteund. Elke andere waarde maakt de vermelding ongeldig. |
| `affinity` | CPU-affiniteit als `group:mask` voor elke processorgroep. De groep is decimaal en het masker bevat maximaal 16 hexadecimale cijfers (64 bits). Meerdere groepen worden door `;` gescheiden (bij het parseren wordt ook `,` geaccepteerd), bijvoorbeeld `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Threadlimiet, een geheel getal van 1 tot 4096. `0` of een ontbrekend token betekent geen limiet. |

Regels:

- Een ontbrekende waarde of het ontbreken van beide tokens `affinity` en `threads` betekent standaardinstellingen.
- Het opslaan van standaardinstellingen (alle processors geselecteerd en geen limiet) verwijdert de waarde.
- Bits voor niet-bestaande logische processors worden weggegooid; het selecteren van elke processor in elke groep wordt behandeld als geen affiniteitsbeperking.
- `threads=0` wordt behandeld als geen limiet.
- Een misvormde waarde of een onbekende `v`-versie wordt behandeld als standaardinstellingen; de pagina en de launcher werken gewoon door.
- Onbekende tokens worden genegeerd.

### Installatieopties: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` schakelt de sectie voor het threadlimiet en het contextmenu-verb in, terwijl een ontbrekende waarde of `0` deze uitschakelt.
- Installatie zonder `-ThreadLimit` schrijft `0` en verwijdert een contextmenu-verb dat door een eerdere installatie is achtergelaten.
- De-installatie verwijdert alleen deze installatieoptie; toepassingsinstellingen en GPU-voorkeuren blijven behouden.

### GPU-voorkeur: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

Dit is de officiële registersteleutel voor grafiekaanstellingen per gebruiker in Windows. De naam van de waarde is het volledige pad naar het `.exe`-bestand en het type is `REG_SZ`. De extensie wijzigt alleen de tokens `GpuPreference` en `SpecificAdapter` en behoudt andere tokens (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...`, enz.) in hun oorspronkelijke volgorde.

| Keuze in de UI | Geschreven waarde |
|---|---|
| Standaard (Windows beslist) | Verwijdert `GpuPreference` en `SpecificAdapter`; verwijdert de hele waarde als er geen andere tokens overblijven |
| Energiezuinig | `GpuPreference=1;` |
| Hoge prestaties | `GpuPreference=2;` |
| Specifieke GPU | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Een ID voor een specifieke adapter wordt uit `DXGI_ADAPTER_DESC1` opgebouwd als `VendorId:04X&DeviceId:04X&SubSysId:08X` (bijvoorbeeld `1002&164E&00000000`), in hoofdletters. `GpuPreference=1073741824` (`0x40000000`) markeert een keuze voor een specifieke adapter die wordt gebruikt door Windows 11 22H2 en nieuwer. Bij het lezen wordt ook `GpuPreference=0;` (standaard) ondersteund.

## Hoe instellingen worden toegepast

### CPU-affiniteit

**Agent op de achtergrond** (`DeviceAffinityAgent.exe`):

- start bij de aanmelding van de gebruiker via `HKCU\...\Run` (of handmatig);
- staat met behulp van de mutex `Local\DeviceAffinityAgent` slechts één instantie toe; stopt onmiddellijk als CPU-affiniteit niet beschikbaar is;
- registreert bestaande PID's bij het opstarten en **wijzigt nooit al actieve processen**;
- controleert processen elke 80 ms (Toolhelp) en opent voor nieuwe PID's deze met `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, leest het volledige pad van de uitvoerbare image en past opgeslagen affiniteit toe indien aanwezig;
- gebruikt `SetProcessAffinityMask` wanneer de selectie binnen één processorgroep valt en overeenkomt met de procesgroep; anders worden CPU sets gebruikt (`SetProcessDefaultCpuSets` voor het proces en `SetThreadSelectedCpuSets` voor bestaande threads, waarbij nieuwe threads de set van het proces overnemen). CPU sets vereisen Windows 10 2004 of nieuwer;
- slaat processen die niet toegankelijk zijn (systeem-, beschermde of verhoogde processen) stilzwijgend over; fouten worden in het logboek geschreven wanneer logboekregistratie is ingeschakeld.

**Launcher** (`DeviceAffinityLauncher.exe`):

- past CPU-affiniteit onmiddellijk toe op een geschorst proces voordat de code ervan wordt uitgevoerd (en op de hoofdthread wanneer CPU sets worden gebruikt), zodat de beperking vanaf het eerste moment geldt en de agent niet vereist is;
- ondersteunt 32-bits toepassingen zonder delegatie voor affiniteit.

### Threadlimiet

Een threadlimiet wordt alleen toegepast wanneer het proces via de launcher wordt gestart en de opgeslagen installatieoptie is ingeschakeld.

1. De launcher leest de instellingen van het doel. Als `threadLimit` beschikbaar is en een limiet is ingesteld, doet hij het volgende:
   - controleert de PE-architectuur van het doel;
   - delegeert x86-doelen op x64 naar `DeviceAffinityLauncher32.exe` met dezelfde argumenten (de 32-bits launcher en `DeviceAffinityHook32.dll` moeten zich naast deze launcher bevinden);
   - controleert voor x64-doelen (of een 32-bits launcher die op x86 is gericht) de bijbehorende `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` naast zichzelf.
2. Het doel wordt in geschorste toestand aangemaakt (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) met een eigen gesorteerd omgevingsblok plus `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. CPU-affiniteit wordt op het geschorste proces toegepast indien geconfigureerd.
4. De launcher maakt een uniek gereedheidsevenement `Local\DeviceAffinityHookReady_<GUID>` per start, geeft de naam ervan aan het doelproces door via `DEVICE_AFFINITY_HOOK_READY_EVENT` en weigert een bestaand evenement. Vervolgens injecteert de launcher een aanroep van `LoadLibraryW("<hook DLL path>")` met `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. Succes vereist zowel een terugcode van de thread die niet nul is als het gereedheidsevenement.
5. De hook-DLL leest `DEVICE_AFFINITY_THREAD_LIMIT` in `DllMain(PROCESS_ATTACH)`, controleert het limiet, installeert een MinHook-hook van `ntdll!NtCreateThreadEx` en geeft pas een gereedheidssignaal af nadat de hook succesvol is ingeschakeld.
6. Als injectie, DLL-laden of hook-installatie mislukt, beëindigt de launcher het geschorste proces en meldt een fout — **de toepassing wordt niet uitgevoerd zonder het gewenste limiet**. Als de hook binnen de DLL mislukt, wordt geen gereedheidssignaal afgegeven en de launcher krijgt een time-out na 1.5 seconden.
7. Nadat de hook succesvol is geïnstalleerd, wordt de hoofdthread hervat.

De `NtCreateThreadEx`-hook:

- houdt een atomaire teller bij (`InterlockedCompareExchange`), aanvankelijk 1 voor de hoofdthread;
- reserveert een plek voordat de oorspronkelijke functie wordt aangeroepen; als `counter >= limit`, wordt `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` meldt fout 565) geretourneerd;
- geeft de reservering vrij als de oorspronkelijke aanroep mislukt;
- wikkelt de startfunctie van elke nieuwe thread en geeft de tellerreservering vrij in `__finally`, zowel bij een normale return als bij SEH-unwinding;
- roept `DisableThreadLibraryCalls` aan, omdat meldingen over het afsluiten van threads niet meer nodig zijn;

Hetzelfde maximum van `4096` wordt gebruikt door de UI, de instellingenparser, de launcher en de hook-DLL.

### GPU-voorkeur

De extensie schrijft of verwijdert alleen `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows bepaalt wanneer de voorkeur wordt toegepast: bij de volgende start van de toepassing en alleen voor toepassingen die DirectX/DXGI gebruiken (grafiekaanstellingen in Windows). Het heeft mogelijk geen effect op OpenGL/Vulkan of andere API's en wordt niet onmiddellijk op een al actief proces toegepast.

## Beperkingen en bekend gedrag

- **Threadlimiet** wordt alleen toegepast op processen die via `DeviceAffinityLauncher.exe` worden gestart (het optionele contextmenu of de directe opdrachtregel). De agent op de achtergrond past geen threadlimieten toe.
- Alleen `NtCreateThreadEx` binnen het doelproces wordt gehookt. Niet geteld worden:
  - threads die zijn gemaakt voordat de hook-DLL wordt geladen (bijvoorbeeld threads die door eerder geladen hulpp-DLL's zijn gemaakt);
  - threads die door een ander proces op afstand zijn gemaakt (bijvoorbeeld externe `CreateRemoteThread`) of via andere mechanismen (sommige systeem- en poolthreads die door de kernel zijn gemaakt);
  - threads die zijn gemaakt terwijl `ntdll!NtCreateThreadEx` wordt omzeild (bijvoorbeeld directe systeemaanroepen).
- Zolang het proces is geschorst voordat de hook is geïnstalleerd, kan de toepassing geen nieuwe threads maken omdat de hoofdthread niet wordt uitgevoerd.
- **Beschermde en anti-cheat-toepassingen**, processen die als administrator zijn gestart wanneer de launcher geen verhoogde rechten heeft, en toepassingen die `CreateRemoteThread` of DLL's van derden blokkeren, kunnen geen threadlimiet krijgen. De launcher meldt een fout en start de toepassing niet. De agent kan geen affiniteit toepassen op processen die hij niet kan benaderen.
- **ARM64/ARM:** threadlimieten worden niet ondersteund en verborgen (hook-DLL's worden alleen voor x86/x64 gebouwd). CPU-affiniteit en GPU-instellingen kunnen volgens de algemene regels nog steeds worden weergegeven, maar er wordt geen hook geïnjecteerd.
- **Vertraging van de agent:** nieuwe processen worden elke 80 ms gecontroleerd. Kortlevende processen kunnen afsluiten of worden uitgevoerd voordat het masker is toegepast; de agent beperkt geen nieuwe threads in een al bestaand proces (de instelling heeft betrekking op procesaffiniteit). PID-hergebruik tussen snapshots is theoretisch mogelijk (de agent kan een nieuw proces voor een bekende PID aanzien en overslaan; het praktische tijdsvenster is klein).
- **Meerdere processorgroepen:** CPU-affiniteit over groepen heen gebruikt CPU sets (zachte affiniteit, Windows 10 2004+); systemen met één groep (tot 64 logische processors) gebruiken een hard masker.
- **GPU:** de instelling is bedoeld voor DirectX/DXGI-toepassingen en wordt na het opnieuw starten van de toepassing van kracht; deze werkt mogelijk niet voor andere API's of actieve processen. `SpecificAdapter` vereist Windows 11 22H2+; op oudere systemen blijven alleen Standaard, Energiezuinig en Hoge prestaties beschikbaar.
- **Shell-extensie:** het tabblad wordt alleen weergegeven voor één geselecteerd `.exe`- of `.lnk`-bestand dat op een `.exe` is gericht. Bij een snelkoppeling wordt het doel opgelost wanneer Eigenschappen wordt geopend; als het doel niet beschikbaar is, wordt het tabblad niet toegevoegd.
- Bij snelkoppelingen wordt de weergavemodus van het venster (`ShowCommand`) gelezen, maar niet door de launcher gebruikt.
- Instellingen zijn van toepassing op het volledige `.exe`-pad. Het hernoemen of verplaatsen van een bestand vereist het opnieuw instellen van de opties; oude registerwaarden blijven aan het oude pad gekoppeld.
- Installatie en registratie zijn per gebruiker; andere accounts moeten de extensie afzonderlijk installeren.

## Logboekregistratie en debuggen

- `DEVICE_AFFINITY_LOG=<file path>` schakelt diagnostische regels (UTF-8) in het opgegeven bestand in. De tag van de regel identificeert het onderdeel: `agent`, `launcher`, `hook` of `page`. Stel de variabele in de omgeving van het gestart proces in (agent, launcher, voorbeeld of Explorer).
- `DEVICE_AFFINITY_NO_UI=1` — in Debug toont de launcher bij fouten geen `MessageBox` (wordt door tests gebruikt); deze testvariabele wordt niet in Release gecompileerd.
- Schakelaars van de launcher:
  - `--wait` — wacht op de toepassing en retourneert de exitcode;
  - `--quiet` — onderdrukt foutvensters en stderr-uitvoer (de foutcode wordt nog steeds geretourneerd);
  - `--help` — toont hulp.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` opent de pagina in een apart proces. `--cpu-demo` is alleen beschikbaar in Debug en vervangt de echte CPU-topologie door een synthetische topologie (één P+E-processor, twee CPU0/CPU1-processors of veel cores) om groepering, `CPU<N>`-labels en scrollen te controleren.

## Bouwen, installeren en testen

Zie **[BUILDING.md](BUILDING.md)** voor systeemvereisten, Release- en Debug-builds, installatie-/de-installatieparameters, registratie in het register en de volledige testopdrachten.

## Projectstructuur

```text
CMakeLists.txt              x64/x86-buildconfiguratie en versie 1.0.0
VERSION                     huidige versie (1.0.0)
build.ps1                   bouwen; tests en probe zijn alleen in Debug
install.ps1                 installatie/verwijdering per gebruiker
scripts/integration-test.ps1 integratietests
scripts/build-standalone.ps1 bouw het zelfstandige x86-SFX-installatieprogramma
scripts/standalone-*         ingebedde schakelaar en native PowerShell-launcher
dist/                       kant-en-klare binaire bestanden (gemaakt door build.ps1)
artifacts/                  uitvoer van zelfstandig SFX (DeviceAffinitySetup.exe)
docs/screenshots/           schermopnamen van de eigenschappenpagina
src/
  common/                   fouten, console, logboek, register, tekenreeksen, omgeving, typen
  core/                     CPU-topologie, GPU/DXGI, GPU-voorkeuren, instellingen,
                            procesaffiniteit, capaciteitscontrole
  hook/                     HookMain.cpp — NtCreateThreadEx-hook-DLL
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — launcher en het parseren van snelkoppelingen
  agent/                    AgentMain.cpp — agent op de achtergrond
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — zelfstandige host voor het voorbeeld van de pagina
  probe/                    ProbeMain.cpp — testprobe (alleen in Debug)
tests/
  TestMain.cpp              kernunit-tests
  ShellSmokeTests.cpp       COM-server en smoketests voor de eigenschappenpagina
third_party/minhook/        meegeleverde MinHook (BSD-2-Clause)
third_party/7zip/           x86 7-Zip SFX-host en melding over het publieke domein
```

## Componenten van derden

- [MinHook](https://github.com/TsudaKageyu/minhook) — bibliotheek voor het hooken van functies, met BSD-2-Clause-licentie (zie `third_party/minhook/LICENSE.txt`). Wordt alleen in de hook-DLL's gebruikt.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — x86-`7zSD.sfx`-zelfextraherende host voor het optionele zelfstandige installatieprogramma, in het publieke domein geplaatst door Igor Pavlov. Het `asInvoker`-manifest en de scripts van DeviceAffinity zijn afzonderlijk; zie `third_party/7zip/`.

## Licentie en naamsvermelding

DeviceAffinity wordt verspreid onder de **MIT-licentie**; zie [LICENSE](LICENSE).

De projectcode is gegenereerd met **DeepSeek V4.1 Flash 1214** en **NemoChonk Nano 95B**. Zie [NOTICE.md](NOTICE.md) voor naamsvermelding en meldingen over componenten van derden.
