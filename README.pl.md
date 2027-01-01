# Rozszerzenie powinowactwa CPU i GPU dla Eksploratora Windows

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Wersja 1.0.0**

DeviceAffinity jest rozszerzeniem powłoki Windows dla bieżącego użytkownika (rozszerzeniem arkusza właściwości), które dodaje kartę **Powinowactwo urządzenia** do okna Właściwości dla plików wykonywalnych i skrótów. Dla każdej aplikacji można:

- wybrać logiczne procesory CPU, na których aplikacja może być uruchamiana (powinowactwo CPU);
- ustawić maksymalną liczbę wątków procesu (limit wątków);
- wybrać preferowany procesor graficzny (GPU) do renderowania.

Rozszerzenie zapewnia także opcjonalne polecenie menu kontekstowego **Uruchom z powinowactwem urządzenia** dla plików `.exe` i skrótów. Agent działający w tle może automatycznie stosować zapisane powinowactwo CPU do nowych procesów.

Wszystko działa **dla bieżącego użytkownika**, bez uprawnień administratora: pliki są instalowane w profilu użytkownika, a rejestracja jest zapisywana pod `HKEY_CURRENT_USER\Software\Classes`.

## Zrzuty ekranu

![Strona właściwości DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Funkcje i dostępność

Karta i jej poszczególne sekcje są wyświetlane tylko wtedy, gdy system operacyjny i sprzęt obsługują daną funkcję:

| Funkcja | Wymagania |
|---|---|
| Powinowactwo CPU (`cpuAffinity`) | Windows 7 (6.1) lub nowszy **oraz** więcej niż jeden logiczny procesor |
| Limit wątków (`threadLimit`) | Obsługa powinowactwa CPU, architektura procesu x86/x64 (nie ARM/ARM64), **oraz** włączona opcja instalatora `-ThreadLimit` (alias `-EnableThreadLimit`) |
| Preferencja GPU (`gpuPreference`) | Windows 10 1803 (10.0.17134) lub nowszy **oraz** co najmniej dwa sprzętowe GPU |
| Konkretny GPU (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) lub nowszy i dozwolona opcja `SpecificGPUOptionApplicable` |

- Jeśli żadna funkcja nie jest dostępna, karta nie jest w ogóle dodawana do Właściwości.
- Niedostępne sekcje są ukrywane, a pozostałe sekcje przesuwają się w górę; stopka opisuje tylko dostępne ustawienia.
- Sprzętowe GPU są wyliczane przez DXGI (`CreateDXGIFactory1`/`EnumAdapters1`). Adaptery programowe, takie jak Microsoft Basic Render Driver, są wykluczane. Wybory konkretnego GPU są deduplikowane według `VendorId&DeviceId&SubSysId`.
- `SpecificGPUOptionApplicable` jest odczytywane jako `REG_DWORD` z `HKLM\Software\Microsoft\DirectX\GraphicsSettings`, a następnie z `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. Jeśli żadna z wartości nie istnieje, opcja jest uważana za dozwoloną, z zastrzeżeniem progu kompilacji 22621.
- Sekcja limitu wątków jest **domyślnie wyłączona**. Polecenie menu kontekstowego `DeviceAffinityLaunch` jest rejestrowane dla `exefile` i `lnkfile` tylko przy włączonej opcji instalatora. Program uruchamiający uwzględnia również tę zapisaną opcję, dlatego wcześniej zapisany limit wątków jest ignorowany, gdy jest ona wyłączona.

## Komponenty

| Komponent | Cel |
|---|---|
| `DeviceAffinityShell.dll` | Serwer rozszerzenia powłoki COM (`IShellExtInit` + `IShellPropSheetExt`) zapewniający kartę Powinowactwo urządzenia |
| `DeviceAffinityLauncher.exe` | Program uruchamiający x64 dla celów `.exe`/`.lnk`, stosujący powinowactwo CPU oraz, po włączeniu, limit wątków (w tym limit oparty na hooku) |
| `DeviceAffinityLauncher32.exe` | Program uruchamiający 32-bitowy; program uruchamiający x64 przekazuje cele x86 z limitem wątków do tego pliku wykonywalnego |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | Biblioteki DLL hooka x64/x86 wykorzystujące hooka inline `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | Agent w tle x64, który stosuje zapisane powinowactwo CPU do nowych procesów |
| `DeviceAffinityPagePreview.exe` | Samodzielny podgląd strony właściwości bez Eksploratora; `--cpu-demo` jest dostępne tylko w wersji Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Narzędzia pomocnicze testów integracyjnych (tylko w wersji Debug) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Podstawowe testy jednostkowe i testy dymne powłoki (tylko w wersji Debug) |

## Szybki start

Instrukcje kompilacji, instalacji, odinstalowania i testów znajdują się w **[BUILDING.md](BUILDING.md)**.
Dla pojedynczego, samodzielnego instalatora x86, który oferuje instalację lub odinstalowanie dla bieżącego użytkownika z oknami dialogowymi potwierdzenia, zbuduj `artifacts\DeviceAffinitySetup.exe` za pomocą
`scripts\build-standalone.ps1`, jak opisano w tym dokumencie.
Nie są wymagane uprawnienia administratora.

Po instalacji otwórz okno Właściwości pliku `.exe` lub skrótu do niego i wybierz **Powinowactwo urządzenia**. Strona ma standardowy rozmiar strony właściwości pliku (356×447 px przy 96 DPI; 203×238 DLU), więc dodanie karty nie powiększa okna Właściwości.

## Użytkowanie

### Karta powinowactwa urządzenia

1. **Powinowactwo CPU**
   - Każdy fizyczny pakiet procesora jest wyświetlany jako osobny blok z polem wyboru grupy i etykietą `CPU0`, `CPU1`, … . W komputerze z jednym pakietem wszystkie logiczne procesory należą do `CPU0`.
   - Logiczne procesory są wyświetlane jako kafelki z polami wyboru bez etykiet tekstowych. Identyfikatory `CPU<N>`, `P<N>`/`E<N>` i `T<M>` oraz rzeczywiste numery logicznych procesorów Windows są dostępne w podpowiedziach.
   - Rdzenie są grupowane według klasy efektywności energetycznej: rdzenie wydajnościowe (P) mają przyciemnioną czerwoną ramkę, a rdzenie efektywne (E) przyciemnioną zieloną ramkę. Bez rdzeni hybrydowych wyświetlana jest tylko grupa P.
   - Wątki SMT w rdzeniu są wyświetlane jako pionowa para. Pole wyboru grupy cyklicznie przechodzi przez wszystkie wątki, wątki nieparzyste, wątki parzyste i żadne dla rdzeni P z SMT; dla innych grup po prostu wybiera lub czyści grupę.
   - Pojedyncze pola wyboru wątków oraz pola wyboru procesorów/grup obsługują nawigację klawiaturą (klawisze strzałek i spacja).
   - Układ dostosowuje się do dostępnej szerokości, preferując symetryczne wiersze. Pionowy pasek przewijania i kółko myszy są dostępne, gdy treść nie mieści się w pionie.
   - Zaznaczenie wszystkich procesorów oznacza brak ograniczenia powinowactwa. Usunięcie zaznaczenia wszystkich procesorów jest odrzucane przy stosowaniu strony; wybierz co najmniej jeden procesor.
2. **Limit wątków procesu** (tylko gdy włączony podczas instalacji)
   - Wprowadź wartość od 1 do 4096. Puste pole lub `0` oznacza brak limitu.
   - Nieprawidłowe wartości i wartości powyżej 4096 są odrzucane z komunikatem o błędzie.
   - Limit jest stosowany tylko wtedy, gdy proces jest uruchamiany za pośrednictwem `DeviceAffinityLauncher.exe`, w tym opcjonalnego polecenia menu kontekstowego.
3. **Preferowany procesor graficzny**
   - Wybory obejmują **Domyślne (Windows decyduje)**, **Oszczędzanie energii**, **Wysoka wydajność** oraz, w obsługiwanych systemach, nazwy konkretnych adapterów.
   - Jeśli zapisany konkretny adapter nie jest już obecny, wybierane jest **Domyślne**.

Stopka wyjaśnia, kiedy stosowane są ustawienia. Gdy agent działa, nowe procesy automatycznie otrzymują powinowactwo CPU, a limit wątków jest stosowany tylko przez program uruchamiający/menu kontekstowe. Bez agenta ustawienia muszą zostać zastosowane przez uruchomienie aplikacji za pośrednictwem programu uruchamiającego. Preferencje GPU są stosowane przez Windows po ponownym uruchomieniu aplikacji korzystających z DirectX.

Ustawienia są zapisywane przez **OK**/**Zastosuj** za pomocą standardowego mechanizmu `PSN_APPLY`.

### Menu kontekstowe i program uruchamiający

Po instalacji z `-ThreadLimit` polecenie **Uruchom z powinowactwem urządzenia** uruchamia:

```text
DeviceAffinityLauncher.exe "<target>"
```

Program uruchamiający:

- rozwiązuje cele `.lnk`, argumenty, katalog roboczy i polecenie wyświetlania za pośrednictwem `IShellLinkW`/`IPersistFile`;
- odczytuje zapisane ustawienia dla pełnej ścieżki pliku wykonywalnego celu;
- przekazuje dodatkowe argumenty wiersza poleceń po ścieżce celu do aplikacji;
- natychmiast stosuje powinowactwo CPU do zawieszonego procesu;
- stosuje limit wątków tylko wtedy, gdy zapisana opcja instalatora jest włączona.

## Języki

Interfejs użytkownika wykorzystuje katalogi tłumaczeń; teksty źródłowe w kodzie pozostają rosyjskie. Obsługiwane języki to **angielski, rosyjski, ukraiński, niemiecki, francuski, hiszpański, włoski, portugalski, polski, niderlandzki, uproszczony chiński, japoński i koreański** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). Angielski jest językiem zapasowym.

Kolejność wyboru języka:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, itp.; akceptowane są skróty oraz nazwy kultur Windows/BCP-47);
2. język interfejsu Windows (`GetUserDefaultUILanguage`);
3. angielski, jeśli język jest nieobsługiwany lub brakuje tłumaczenia.

Tytuł karty, elementy sterujące strony, standardowe przyciski arkusza właściwości, podpowiedzi CPU, wyjaśnienia w stopce, komunikaty walidacji, pomoc podglądu i tytuł menu kontekstowego mają natywne wersje językowe. Dynamiczne ścieżki, nazwy plików, nazwy GPU i nazwy procesorów są zachowywane. Techniczne komunikaty programu uruchamiającego, rejestru i wstrzykiwania DLL korzystają z pełnego angielskiego katalogu jako zapasowego. Dzienniki diagnostyczne zachowują oryginalne techniczne komunikaty, aby biblioteka DLL hooka nie zależała od `user32` wewnątrz procesu docelowego.

Instalator używa tego samego identyfikatora LANGID Win32 i nadpisania `DEVICE_AFFINITY_LANG`, dlatego rejestruje tytuł menu kontekstowego w wybranym języku. Uruchom instalator ponownie po zmianie języka Windows lub nadpisania, aby zaktualizować zarejestrowany tytuł. `build.ps1` wyświetla komunikaty pomocnicze po angielsku.

## Formaty rejestru

### Ustawienia aplikacji: `HKCU\Software\DeviceAffinity\Applications`

- Nazwa wartości: pełna ścieżka do pliku `.exe`, zwrócona przez kanonizację ścieżki.
- Typ: `REG_SZ`.
- Format: sekwencja tokenów `key=value;` ze średnikiem na końcu:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Znaczenie |
|---|---|
| `v` | Wersja formatu; obsługiwana jest tylko `1`. Każda inna wartość unieważnia wpis. |
| `affinity` | Powinowactwo CPU jako `group:mask` dla każdej grupy procesorów. Grupa jest dziesiętna, a maska zawiera do 16 cyfr szesnastkowych (64 bity). Wiele grup jest oddzielanych przez `;` (przy parsowaniu akceptowany jest także `,`), na przykład `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Limit wątków, liczba całkowita od 1 do 4096. `0` lub brak tokena oznacza brak limitu. |

Zasady:

- Brak wartości lub brak obu tokenów `affinity` i `threads` oznacza ustawienia domyślne.
- Zapisanie ustawień domyślnych (zaznaczenie wszystkich procesorów i brak limitu) usuwa wartość.
- Bity odpowiadające nieistniejącym logicznym procesorom są odrzucane; zaznaczenie każdego procesora w każdej grupie jest traktowane jako brak ograniczenia powinowactwa.
- `threads=0` jest traktowane jako brak limitu.
- Niepoprawna wartość lub nieznana wersja `v` jest traktowana jako ustawienia domyślne; strona i program uruchamiający nadal działają.
- Nieznane tokeny są ignorowane.

### Opcje instalatora: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` włącza sekcję limitu wątków i polecenie menu kontekstowego, podczas gdy brak wartości lub `0` je wyłącza.
- Instalacja bez `-ThreadLimit` zapisuje `0` i usuwa polecenie menu kontekstowego pozostawione przez wcześniejszą instalację.
- Odinstalowanie usuwa tylko tę opcję instalatora; ustawienia aplikacji i preferencje GPU są zachowywane.

### Preferencja GPU: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

To oficjalny klucz ustawień grafiki Windows dla bieżącego użytkownika. Nazwa wartości to pełna ścieżka do pliku `.exe`, a typ to `REG_SZ`. Rozszerzenie zmienia tylko tokeny `GpuPreference` i `SpecificAdapter` oraz zachowuje inne tokeny (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...` itp.) w oryginalnej kolejności.

| Wybór w interfejsie | Zapisywana wartość |
|---|---|
| Domyślne (Windows decyduje) | Usuwa `GpuPreference` i `SpecificAdapter`; usuwa całą wartość, jeśli nie pozostają żadne inne tokeny |
| Oszczędzanie energii | `GpuPreference=1;` |
| Wysoka wydajność | `GpuPreference=2;` |
| Konkretny GPU | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Identyfikator konkretnego adaptera jest tworzony z `DXGI_ADAPTER_DESC1` jako `VendorId:04X&DeviceId:04X&SubSysId:08X` (na przykład `1002&164E&00000000`), wielkimi literami. `GpuPreference=1073741824` (`0x40000000`) oznacza wybór konkretnego adaptera używany przez Windows 11 22H2 i nowsze. Podczas odczytu obsługiwane jest również `GpuPreference=0;` (domyślne).

## Jak stosowane są ustawienia

### Powinowactwo CPU

**Agent w tle** (`DeviceAffinityAgent.exe`):

- uruchamia się przy logowaniu użytkownika przez `HKCU\...\Run` (lub ręcznie);
- zezwala tylko na jedno wystąpienie za pomocą muteksa `Local\DeviceAffinityAgent`; natychmiast kończy działanie, jeśli powinowactwo CPU jest niedostępne;
- rejestruje istniejące PID podczas uruchomienia i **nigdy nie modyfikuje już działających procesów**;
- co 80 ms (Toolhelp) sprawdza procesy i dla nowych PID otwiera je z `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, odczytuje pełną ścieżkę obrazu i, jeśli istnieje, stosuje zapisane powinowactwo;
- używa `SetProcessAffinityMask`, gdy zaznaczenie znajduje się w jednej grupie procesorów i odpowiada grupie procesu; w przeciwnym razie używa zestawów CPU (`SetProcessDefaultCpuSets` dla procesu i `SetThreadSelectedCpuSets` dla istniejących wątków, przy czym nowe wątki dziedziczą zestaw procesu). Zestawy CPU wymagają Windows 10 2004 lub nowszego;
- cicho pomija procesy, do których nie ma dostępu (systemowe, chronione lub z podwyższonymi uprawnieniami); błędy są zapisywane w dzienniku, gdy włączone jest logowanie.

**Program uruchamiający** (`DeviceAffinityLauncher.exe`):

- natychmiast stosuje powinowactwo CPU do zawieszonego procesu przed uruchomieniem jego kodu (oraz do wątku głównego, gdy używane są zestawy CPU), dzięki czemu ograniczenie obowiązuje od pierwszego momentu i nie wymaga agenta;
- obsługuje aplikacje 32-bitowe bez delegowania dla powinowactwa.

### Limit wątków

Limit wątków jest stosowany tylko wtedy, gdy proces jest uruchamiany przez program uruchamiający i zapisana opcja instalatora jest włączona.

1. Program uruchamiający odczytuje ustawienia celu. Jeśli `threadLimit` jest dostępne i ustawiony jest limit, wykonuje:
   - sprawdza architekturę PE celu;
   - deleguje cele x86 na x64 do `DeviceAffinityLauncher32.exe` z tymi samymi argumentami (program uruchamiający 32-bitowy i `DeviceAffinityHook32.dll` muszą znajdować się obok niego);
   - dla celów x64 (lub programu uruchamiającego 32-bitowego dla celów x86) sprawdza obecność odpowiedniej `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` obok siebie.
2. Cel jest tworzony w stanie zawieszonym (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) z własnym posortowanym blokiem środowiska oraz `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. Jeśli skonfigurowano, powinowactwo CPU jest stosowane do zawieszonego procesu.
4. Program uruchamiający tworzy unikalne zdarzenie `Local\DeviceAffinityHookReady_<GUID>` dla każdego uruchomienia, przekazuje jego nazwę procesowi docelowemu przez `DEVICE_AFFINITY_HOOK_READY_EVENT` i odrzuca już istniejące zdarzenie. Następnie wstrzykuje wywołanie `LoadLibraryW("<hook DLL path>")` za pomocą `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. Powodzenie wymaga zarówno niezerowego kodu zwracanego wątku, jak i zdarzenia gotowości.
5. Biblioteka DLL hooka odczytuje `DEVICE_AFFINITY_THREAD_LIMIT` w `DllMain(PROCESS_ATTACH)`, sprawdza limit, instaluje hook MinHook dla `ntdll!NtCreateThreadEx` i sygnalizuje gotowość dopiero po pomyślnym włączeniu hooka.
6. Jeśli wstrzyknięcie, ładowanie biblioteki DLL lub instalacja hooka nie powiedzie się, program uruchamiający kończy zawieszony proces i zgłasza błąd — **aplikacja nie uruchamia się bez żądanego limitu**. Jeśli hook nie powiedzie się wewnątrz biblioteki DLL, gotowość nie jest sygnalizowana, a program uruchamiający kończy oczekiwanie po 1,5 sekundy.
7. Po pomyślnej instalacji hooka wątek główny jest wznawiany.

Hook `NtCreateThreadEx`:

- utrzymuje atomowy licznik (`InterlockedCompareExchange`), początkowo równy 1 dla wątku głównego;
- rezerwuje slot przed wywołaniem oryginalnej funkcji; jeśli `counter >= limit`, zwraca `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` zgłasza błąd 565);
- zwalnia rezerwację, jeśli oryginalne wywołanie nie powiedzie się;
- owija funkcję startową każdego nowego wątku i zwalnia zarezerwowany slot w `__finally` — przy normalnym powrocie i podczas rozwijania SEH;
- wywołuje `DisableThreadLibraryCalls`, ponieważ powiadomienia o zakończeniu wątków nie są już potrzebne.

Ten sam maksymalny limit `4096` jest stosowany przez interfejs użytkownika, parser ustawień, program uruchamiający i bibliotekę DLL hooka.

### Preferencja GPU

Rozszerzenie tylko zapisuje lub usuwa `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows decyduje, kiedy stosować preferencję: przy następnym uruchomieniu aplikacji i tylko dla aplikacji korzystających z DirectX/DXGI (Ustawienia grafiki Windows). Może nie wpływać na OpenGL/Vulkan lub inne API i nie jest stosowane natychmiast do już działającego procesu.

## Ograniczenia i znane zachowania

- **Limit wątków** jest stosowany tylko do procesów uruchamianych przez `DeviceAffinityLauncher.exe` (opcjonalne menu kontekstowe lub bezpośredni wiersz poleceń). Agent w tle nie stosuje limitów wątków.
- Hookowany jest tylko `NtCreateThreadEx` wewnątrz procesu docelowego. Nie są liczone:
  - wątki utworzone przed załadowaniem biblioteki DLL hooka (na przykład wątki utworzone przez wcześniej załadowane biblioteki DLL pomocnicze);
  - wątki utworzone zdalnie przez inny proces (na przykład zewnętrzne `CreateRemoteThread`) lub innymi mechanizmami (niektóre wątki systemowe i puli tworzone przez jądro);
  - wątki utworzone przy obejściu `ntdll!NtCreateThreadEx` (na przykład bezpośrednie wywołania systemowe).
- Podczas zawieszenia procesu przed instalacją hooka aplikacja nie może tworzyć nowych wątków, ponieważ jej wątek główny nie działa.
- **Aplikacje chronione i antycheatowe**, procesy uruchomione jako administrator, gdy program uruchamiający nie ma podwyższonych uprawnień, oraz aplikacje blokujące `CreateRemoteThread` lub biblioteki DLL innych firm nie mogą otrzymać limitu wątków. Program uruchamiający zgłasza błąd i nie uruchamia aplikacji. Agent nie może zastosować powinowactwa do procesów, do których nie ma dostępu.
- **ARM64/ARM:** limity wątków są nieobsługiwane i ukryte (biblioteki DLL hooka są kompilowane tylko dla x86/x64). Powinowactwo CPU i ustawienia GPU mogą być nadal wyświetlane zgodnie z ogólnymi zasadami, ale hook nie jest wstrzykiwany.
- **Opóźnienie agenta:** nowe procesy są sprawdzane co 80 ms. Procesy krótkotrwałe mogą zakończyć działanie lub wykonać się przed zastosowaniem maski; agent nie ogranicza nowych wątków w już istniejącym procesie (ustawienie dotyczy powinowactwa procesu). Ponowne wykorzystanie PID między migawkami jest teoretycznie możliwe (agent może pomylić nowy proces ze znanym PID i go pominąć; praktyczne okno jest małe).
- **Wiele grup procesorów:** powinowactwo CPU między grupami wykorzystuje zestawy CPU (miękkie powinowactwo, Windows 10 2004+); systemy z jedną grupą (do 64 logicznych procesorów) wykorzystują twardą maskę.
- **GPU:** ustawienie jest przeznaczone dla aplikacji DirectX/DXGI i zaczyna działać po ponownym uruchomieniu aplikacji; może nie działać dla innych API lub działających procesów. `SpecificAdapter` wymaga Windows 11 22H2+; w starszych systemach dostępne pozostają tylko Domyślne, Oszczędzanie energii i Wysoka wydajność.
- **Rozszerzenie powłoki:** karta jest wyświetlana tylko dla jednego zaznaczonego pliku `.exe` lub `.lnk` wskazującego plik `.exe`. Dla skrótu cel jest rozwiązywany po otwarciu Właściwości; jeśli cel jest niedostępny, karta nie jest dodawana.
- Dla skrótów tryb wyświetlania okna (`ShowCommand`) jest odczytywany, ale nie jest używany przez program uruchamiający.
- Ustawienia dotyczą pełnej ścieżki `.exe`. Zmiana nazwy lub przeniesienie pliku wymaga ponownego ustawienia opcji; stare wartości rejestru pozostają powiązane ze starą ścieżką.
- Instalacja i rejestracja są dla bieżącego użytkownika; inne konta muszą osobno zainstalować rozszerzenie.

## Logowanie i debugowanie

- `DEVICE_AFFINITY_LOG=<file path>` włącza diagnostyczne linie (UTF-8) w wskazanym pliku. Tag linii identyfikuje komponent: `agent`, `launcher`, `hook` lub `page`. Ustaw zmienną w środowisku uruchamianego procesu (agent, program uruchamiający, podgląd lub Eksplorator).
- `DEVICE_AFFINITY_NO_UI=1` — w wersji Debug program uruchamiający nie wyświetla `MessageBox` przy błędach (używane przez testy); ta zmienna testowa nie jest kompilowana do wersji Release.
- Przełączniki programu uruchamiającego:
  - `--wait` — poczekaj na aplikację i zwróć jej kod wyjścia;
  - `--quiet` — tłumij okna błędów i dane wyjściowe stderr (kod błędu jest nadal zwracany);
  - `--help` — wyświetl pomoc.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` otwiera stronę w osobnym procesie. `--cpu-demo` jest dostępne tylko w wersji Debug i zastępuje syntetyczną topologię CPU (jeden procesor P+E, dwa procesory CPU0/CPU1 lub wiele rdzeni) do sprawdzania grupowania, etykiet `CPU<N>` i przewijania.

## Kompilacja, instalacja i testy

Zobacz **[BUILDING.md](BUILDING.md)**, aby poznać wymagania wstępne, kompilacje Release i Debug, parametry instalacji/odinstalowania, rejestrację w rejestrze oraz pełne polecenia testów.

## Struktura projektu

```text
CMakeLists.txt              konfiguracja kompilacji x64/x86 i wersja 1.0.0
VERSION                     bieżąca wersja (1.0.0)
build.ps1                   kompilacja; testy i probe są tylko w wersji Debug
install.ps1                 instalacja/usuwanie dla bieżącego użytkownika
scripts/integration-test.ps1 testy integracyjne
scripts/build-standalone.ps1 kompiluj samodzielny instalator x86 SFX
scripts/standalone-*         wbudowany przełącznik i natywny program uruchamiający PowerShell
dist/                       gotowe pliki binarne (tworzone przez build.ps1)
artifacts/                  wynik samodzielnego SFX (DeviceAffinitySetup.exe)
docs/screenshots/           zrzuty ekranu strony właściwości
src/
  common/                   błędy, konsola, dziennik, rejestr, teksty, środowisko, typy
  core/                     topologia CPU, GPU/DXGI, preferencje GPU, ustawienia,
                            powinowactwo procesu, brama możliwości
  hook/                     HookMain.cpp — biblioteka DLL hooka NtCreateThreadEx
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — program uruchamiający i analiza skrótów
  agent/                    AgentMain.cpp — agent w tle
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — samodzielny host podglądu strony
  probe/                    ProbeMain.cpp — probe testowy (tylko w wersji Debug)
tests/
  TestMain.cpp              podstawowe testy jednostkowe
  ShellSmokeTests.cpp       testy dymne serwera COM i strony właściwości
third_party/minhook/        dołączony MinHook (BSD-2-Clause)
third_party/7zip/           host x86 7-Zip SFX i informacja o domenie publicznej
```

## Komponenty innych firm

- [MinHook](https://github.com/TsudaKageyu/minhook) — biblioteka do hooka funkcji, licencja BSD-2-Clause (zobacz `third_party/minhook/LICENSE.txt`). Używana tylko w bibliotekach DLL hooka.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — host samo rozpakowujący x86 `7zSD.sfx` dla opcjonalnego samodzielnego instalatora, umieszczony w domenie publicznej przez Igora Pavlova. Manifest `asInvoker` i skrypty DeviceAffinity są oddzielne; zobacz `third_party/7zip/`.

## Licencja i atrybucja

DeviceAffinity jest dystrybuowane na **licencji MIT**; zobacz [LICENSE](LICENSE).

Kod projektu został wygenerowany za pomocą **DeepSeek V4.1 Flash 1214** i **NemoChonk Nano 95B**. Zobacz [NOTICE.md](NOTICE.md), aby poznać atrybucję i powiadomienia o komponentach innych firm.
