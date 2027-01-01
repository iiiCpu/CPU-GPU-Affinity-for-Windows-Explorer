# Extension d’affinité CPU et GPU pour Windows Explorer

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Version 1.0.0**

DeviceAffinity est une extension du shell Windows par utilisateur (extension de feuille de propriétés) qui ajoute un onglet **Affinité du périphérique** à la fenêtre Propriétés des fichiers exécutables et des raccourcis. Pour chaque application, vous pouvez :

- sélectionner les processeurs logiques sur lesquels l’application peut s’exécuter (affinité CPU) ;
- définir un nombre maximal de threads de processus (limite de threads) ;
- choisir un processeur graphique (GPU) préféré pour le rendu.

L’extension fournit également une commande facultative du menu contextuel **Exécuter avec affinité du périphérique** pour les fichiers `.exe` et les raccourcis. Un agent en arrière-plan peut appliquer automatiquement l’affinité CPU enregistrée aux nouveaux processus.

Tout fonctionne **par utilisateur**, sans droits d’administrateur : les fichiers sont installés dans le profil utilisateur et l’enregistrement est écrit sous `HKEY_CURRENT_USER\Software\Classes`.

## Captures d’écran

![Page de propriétés DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Fonctionnalités et disponibilité

L’onglet et ses sections individuelles ne sont affichés que si le système d’exploitation et le matériel prennent en charge la fonctionnalité :

| Fonctionnalité | Conditions requises |
|---|---|
| Affinité CPU (`cpuAffinity`) | Windows 7 (6.1) ou ultérieur **et** plus d’un processeur logique |
| Limite de threads (`threadLimit`) | Prise en charge de l’affinité CPU, architecture de processus x86/x64 (pas ARM/ARM64), **et** option d’installation `-ThreadLimit` (alias `-EnableThreadLimit`) activée |
| Préférence GPU (`gpuPreference`) | Windows 10 1803 (10.0.17134) ou ultérieur **et** au moins deux GPU matériels |
| GPU spécifique (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) ou ultérieur, et option `SpecificGPUOptionApplicable` autorisée |

- Si aucune fonctionnalité n’est disponible, l’onglet n’est pas ajouté du tout à Propriétés.
- Les sections indisponibles sont masquées et les sections restantes sont remontées ; le pied de page décrit uniquement les paramètres disponibles.
- Les GPU matériels sont énumérés via DXGI (`CreateDXGIFactory1`/`EnumAdapters1`). Les adaptateurs logiciels tels que Microsoft Basic Render Driver sont exclus. Les choix de GPU spécifiques sont dédupliqués par `VendorId&DeviceId&SubSysId`.
- `SpecificGPUOptionApplicable` est lu en tant que `REG_DWORD` depuis `HKLM\Software\Microsoft\DirectX\GraphicsSettings`, puis depuis `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. Si aucune de ces valeurs n’existe, l’option est considérée comme autorisée, sous réserve du seuil de build 22621.
- La section de limite de threads est **désactivée par défaut**. Le verbe du menu contextuel `DeviceAffinityLaunch` est enregistré pour `exefile` et `lnkfile` uniquement lorsque l’option d’installation est activée. Le lanceur respecte également cette option enregistrée ; une limite de threads précédemment enregistrée est donc ignorée tant qu’elle est désactivée.

## Composants

| Composant | Objectif |
|---|---|
| `DeviceAffinityShell.dll` | Serveur d’extension de shell COM (`IShellExtInit` + `IShellPropSheetExt`) fournissant l’onglet Affinité du périphérique |
| `DeviceAffinityLauncher.exe` | Lanceur x64 pour les cibles `.exe`/`.lnk`, appliquant l’affinité CPU et, si activée, la limite de threads (y compris la limitation par hook) |
| `DeviceAffinityLauncher32.exe` | Lanceur 32 bits ; le lanceur x64 délègue les cibles x86 avec une limite de threads à cet exécutable |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | DLL de hook x64/x86 utilisant un hook inline de `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | Agent x64 en arrière-plan qui applique l’affinité CPU enregistrée aux nouveaux processus |
| `DeviceAffinityPagePreview.exe` | Aperçu autonome de la page de propriétés sans Explorer ; `--cpu-demo` est disponible uniquement en Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Utilitaires auxiliaires de tests d’intégration (Debug uniquement) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Tests unitaires principaux et tests de fumée du shell (Debug uniquement) |

## Démarrage rapide

Les instructions de compilation, d’installation, de désinstallation et de tests figurent dans **[BUILDING.md](BUILDING.md)**.
Pour obtenir un programme d’installation x86 unique et autonome proposant une installation ou une désinstallation par utilisateur avec
des boîtes de dialogue de confirmation, compilez `artifacts\DeviceAffinitySetup.exe` à l’aide de
`scripts\build-standalone.ps1` comme décrit ici. Aucun droit d’administrateur n’est requis.

Après l’installation, ouvrez la fenêtre Propriétés d’un fichier `.exe` ou d’un raccourci vers un tel fichier, puis sélectionnez **Affinité du périphérique**. La page a la taille standard d’une page de propriétés de fichier (356×447 px à 96 DPI ; 203×238 DLU), donc l’ajout de l’onglet n’agrandit pas la fenêtre Propriétés.

## Utilisation

### Onglet Affinité du périphérique

1. **Affinité CPU**
   - Chaque boîtier de processeur physique est affiché comme un bloc distinct avec une case à cocher de groupe et une étiquette `CPU0`, `CPU1`, … . Sur une machine à boîtier unique, tous les processeurs logiques appartiennent à `CPU0`.
   - Les processeurs logiques sont affichés sous forme de mosaïques de cases à cocher sans étiquette textuelle. Les identifiants `CPU<N>`, `P<N>`/`E<N>` et `T<M>`, ainsi que les numéros réels de processeurs logiques Windows, sont disponibles dans les info-bulles.
   - Les cœurs sont regroupés par classe d’efficacité : les cœurs de performance (P) utilisent une bordure rouge discrète et les cœurs d’efficacité (E) une bordure verte discrète. Sans cœurs hybrides, seul le groupe P est affiché.
   - Les threads SMT d’un cœur sont affichés comme une paire verticale. La case à cocher du groupe fait passer successivement par tous les threads, les threads impairs, les threads pairs et aucun pour les cœurs P avec SMT ; pour les autres groupes, elle sélectionne ou efface simplement le groupe.
   - Les cases à cocher de threads individuels et les cases à cocher des processeurs/groupes prennent en charge la navigation au clavier (touches fléchées et Espace).
   - La disposition s’adapte à la largeur disponible, en privilégiant des lignes symétriques. Une barre de défilement verticale et la molette de la souris sont disponibles lorsque le contenu ne tient pas verticalement.
   - Sélectionner tous les processeurs signifie aucune restriction d’affinité. Le fait de tout désélectionner est refusé lors de l’application de la page ; sélectionnez au moins un processeur.
2. **Limite de threads du processus** (uniquement si activée lors de l’installation)
   - Saisissez une valeur de 1 à 4096. Un champ vide ou `0` signifie aucune limite.
   - Les valeurs non valides et les valeurs supérieures à 4096 sont refusées avec un message d’erreur.
   - La limite s’applique uniquement lorsque le processus est lancé via `DeviceAffinityLauncher.exe`, y compris la commande facultative du menu contextuel.
3. **Processeur graphique préféré**
   - Les choix comprennent **Par défaut (Windows décide)**, **Économie d’énergie**, **Hautes performances** et, sur les systèmes pris en charge, les noms d’adaptateurs spécifiques.
   - Si un adaptateur spécifique enregistré n’est plus présent, **Par défaut** est sélectionné.

Le pied de page explique quand les paramètres s’appliquent. Avec l’agent en exécution, les nouveaux processus reçoivent automatiquement l’affinité CPU et la limite de threads s’applique uniquement via le lanceur/le menu contextuel. Sans l’agent, les paramètres doivent être appliqués en lançant via le lanceur. Les préférences GPU sont appliquées par Windows après le redémarrage de l’application pour les applications DirectX.

Les paramètres sont enregistrés via **OK**/**Appliquer**, avec le mécanisme standard `PSN_APPLY`.

### Menu contextuel et lanceur

Lors d’une installation avec `-ThreadLimit`, la commande **Exécuter avec affinité du périphérique** lance :

```text
DeviceAffinityLauncher.exe "<target>"
```

Le lanceur :

- résout les cibles `.lnk`, les arguments, le répertoire de travail et la commande d’affichage via `IShellLinkW`/`IPersistFile` ;
- lit les paramètres enregistrés pour le chemin complet de l’exécutable cible ;
- transmet des arguments de ligne de commande supplémentaires après le chemin de la cible à l’application ;
- applique l’affinité CPU immédiatement à un processus suspendu ;
- applique la limite de threads uniquement lorsque l’option d’installation enregistrée est activée.

## Langues

L’interface utilise des catalogues de traduction ; les chaînes sources dans le code restent en russe. Les langues prises en charge sont **anglais, russe, ukrainien, allemand, français, espagnol, italien, portugais, polonais, néerlandais, chinois simplifié, japonais et coréen** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). L’anglais sert de solution de repli.

Ordre de sélection de la langue :

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, etc. ; les codes courts et les noms de culture Windows/BCP-47 sont acceptés) ;
2. la langue de l’interface Windows (`GetUserDefaultUILanguage`) ;
3. l’anglais si la langue n’est pas prise en charge ou si une traduction manque.

Le titre de l’onglet, les contrôles de la page, les boutons standard de la feuille de propriétés, les info-bulles CPU, les explications du pied de page, les messages de validation, l’aide de l’aperçu et le titre du menu contextuel disposent de traductions natives. Les chemins dynamiques, noms de fichiers, noms de GPU et noms de processeurs sont préservés. Les messages techniques du lanceur, du registre et de l’injection de DLL utilisent le catalogue anglais complet comme solution de repli. Les journaux de diagnostic conservent les messages techniques d’origine afin que la DLL de hook ne dépende pas de `user32` dans le processus cible.

Le programme d’installation utilise le même LANGID Win32 et le même remplacement `DEVICE_AFFINITY_LANG`, et enregistre donc le titre du menu contextuel dans la langue sélectionnée. Relancez le programme d’installation après avoir changé la langue Windows ou le remplacement pour mettre à jour le titre enregistré. `build.ps1` affiche ses messages auxiliaires en anglais.

## Formats du registre

### Paramètres de l’application : `HKCU\Software\DeviceAffinity\Applications`

- Nom de la valeur : chemin complet du fichier `.exe`, tel que retourné par la canonicalisation du chemin.
- Type : `REG_SZ`.
- Format : une séquence de jetons `key=value;` avec un point-virgule final :

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Jeton | Signification |
|---|---|
| `v` | Version du format ; seule `1` est prise en charge. Toute autre valeur invalide l’entrée. |
| `affinity` | Affinité CPU sous la forme `group:mask` pour chaque groupe de processeurs. Le groupe est en décimal et le masque contient jusqu’à 16 chiffres hexadécimaux (64 bits). Plusieurs groupes sont séparés par `;` (`,` est également accepté lors de l’analyse), par exemple `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Limite de threads, un entier de 1 à 4096. `0` ou un jeton absent signifie aucune limite. |

Règles :

- Une valeur manquante ou l’absence des deux jetons `affinity` et `threads` signifie les paramètres par défaut.
- L’enregistrement des paramètres par défaut (tous les processeurs sélectionnés et aucune limite) supprime la valeur.
- Les bits correspondant à des processeurs logiques inexistants sont supprimés ; sélectionner tous les processeurs de tous les groupes est traité comme une absence de restriction d’affinité.
- `threads=0` est traité comme aucune limite.
- Une valeur mal formée ou une version `v` inconnue est traitée comme les paramètres par défaut ; la page et le lanceur continuent de fonctionner.
- Les jetons inconnus sont ignorés.

### Options du programme d’installation : `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled` : `REG_DWORD` ; `1` active la section de limite de threads et le verbe du menu contextuel, tandis qu’une valeur manquante ou `0` les désactive.
- Une installation sans `-ThreadLimit` écrit `0` et supprime un verbe du menu contextuel laissé par une installation antérieure.
- La désinstallation supprime uniquement cette option du programme d’installation ; les paramètres des applications et les préférences GPU sont préservés.

### Préférence GPU : `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

C’est la clé officielle des paramètres Windows Graphics par utilisateur. Le nom de la valeur est le chemin complet du fichier `.exe` et le type est `REG_SZ`. L’extension ne modifie que les jetons `GpuPreference` et `SpecificAdapter` et préserve les autres jetons (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...`, etc.) dans leur ordre d’origine.

| Choix dans l’interface | Valeur écrite |
|---|---|
| Par défaut (Windows décide) | Supprime `GpuPreference` et `SpecificAdapter` ; supprime toute la valeur s’il ne reste aucun autre jeton |
| Économie d’énergie | `GpuPreference=1;` |
| Hautes performances | `GpuPreference=2;` |
| GPU spécifique | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Un ID d’adaptateur spécifique est formé à partir de `DXGI_ADAPTER_DESC1` sous la forme `VendorId:04X&DeviceId:04X&SubSysId:08X` (par exemple, `1002&164E&00000000`), en majuscules. `GpuPreference=1073741824` (`0x40000000`) marque un choix d’adaptateur spécifique utilisé par Windows 11 22H2 et versions ultérieures. Lors de la lecture, `GpuPreference=0;` (par défaut) est également pris en charge.

## Comment les paramètres sont appliqués

### Affinité CPU

**Agent en arrière-plan** (`DeviceAffinityAgent.exe`) :

- se lance à la connexion de l’utilisateur via `HKCU\...\Run` (ou manuellement) ;
- n’autorise qu’une seule instance à l’aide du mutex `Local\DeviceAffinityAgent` ; se termine immédiatement si l’affinité CPU n’est pas disponible ;
- enregistre les PID existants au démarrage et **ne modifie jamais les processus déjà en exécution** ;
- interroge les processus toutes les 80 ms (Toolhelp) et, pour les nouveaux PID, les ouvre avec `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, lit le chemin complet de l’image et applique l’affinité enregistrée si elle est présente ;
- utilise `SetProcessAffinityMask` lorsque la sélection est dans un seul groupe de processeurs et correspond au groupe du processus ; sinon, utilise des CPU sets (`SetProcessDefaultCpuSets` pour le processus et `SetThreadSelectedCpuSets` pour les threads existants, les nouveaux threads héritant de l’ensemble du processus). Les CPU sets nécessitent Windows 10 2004 ou ultérieur ;
- ignore silencieusement les processus auxquels il ne peut pas accéder (système, protégés ou élevés) ; les erreurs sont écrites dans le journal lorsque la journalisation est activée.

**Lanceur** (`DeviceAffinityLauncher.exe`) :

- applique immédiatement l’affinité CPU à un processus suspendu avant l’exécution de son code (et au thread principal lorsque des CPU sets sont utilisés), afin que la restriction s’applique dès le premier instant et ne nécessite pas l’agent ;
- prend en charge les applications 32 bits sans délégation pour l’affinité.

### Limite de threads

Une limite de threads n’est appliquée que lorsque le processus est lancé via le lanceur et que l’option d’installation enregistrée est activée.

1. Le lanceur lit les paramètres de la cible. Si `threadLimit` est disponible et qu’une limite est définie, il :
   - vérifie l’architecture PE de la cible ;
   - délègue les cibles x86 sur x64 à `DeviceAffinityLauncher32.exe` avec les mêmes arguments (le lanceur 32 bits et `DeviceAffinityHook32.dll` doivent se trouver à côté de lui) ;
   - pour les cibles x64 (ou un lanceur 32 bits ciblant x86), vérifie la présence des `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` correspondants à côté de lui.
2. La cible est créée suspendue (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) avec son propre bloc d’environnement trié, auquel s’ajoute `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. L’affinité CPU est appliquée au processus suspendu si elle est configurée.
4. Le lanceur crée un événement de disponibilité unique pour chaque lancement, `Local\DeviceAffinityHookReady_<GUID>`, transmet son nom au processus cible via `DEVICE_AFFINITY_HOOK_READY_EVENT` et refuse un événement déjà existant. Il injecte ensuite un appel à `LoadLibraryW("<hook DLL path>")` à l’aide de `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. La réussite requiert à la fois un code de retour de thread non nul et l’événement de disponibilité.
5. La DLL de hook lit `DEVICE_AFFINITY_THREAD_LIMIT` dans `DllMain(PROCESS_ATTACH)`, vérifie la limite, installe un hook MinHook de `ntdll!NtCreateThreadEx` et signale la disponibilité uniquement après l’activation réussie du hook.
6. Si l’injection, le chargement de la DLL ou l’installation du hook échoue, le lanceur termine le processus suspendu et signale une erreur — **l’application ne s’exécute pas sans la limite demandée**. Si le hook échoue dans la DLL, la disponibilité n’est pas signalée et le lanceur expire après 1,5 seconde.
7. Après l’installation réussie du hook, le thread principal est repris.

Le hook `NtCreateThreadEx` :

- maintient un compteur atomique (`InterlockedCompareExchange`), initialement à 1 pour le thread principal ;
- réserve un emplacement avant d’appeler la fonction d’origine ; si `counter >= limit`, il retourne `STATUS_TOO_MANY_THREADS` (`0xC0000129` ; `CreateThread` signale l’erreur 565) ;
- libère la réservation si l’appel d’origine échoue ;
- Enveloppe la fonction de démarrage de chaque nouveau thread et libère la réservation du compteur dans `__finally`, lors d’un retour normal comme lors d’un unwinding SEH ;
- Appelle `DisableThreadLibraryCalls`, car les notifications de sortie des threads ne sont plus nécessaires.

Le même maximum `4096` est utilisé par l’interface, l’analyseur de paramètres, le lanceur et la DLL de hook.

### Préférence GPU

L’extension écrit ou supprime uniquement `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows décide quand appliquer la préférence : au prochain lancement de l’application et uniquement pour les applications utilisant DirectX/DXGI (paramètres Windows Graphics). Elle peut ne pas affecter OpenGL/Vulkan ou d’autres API et n’est pas appliquée immédiatement à un processus déjà en exécution.

## Limites et comportement connu

- **Limite de threads** : elle s’applique uniquement aux processus lancés via `DeviceAffinityLauncher.exe` (le menu contextuel facultatif ou la ligne de commande directe). L’agent en arrière-plan n’applique pas de limites de threads.
- Seul `NtCreateThreadEx` dans le processus cible est intercepté. Ne sont pas comptés :
  - les threads créés avant le chargement de la DLL de hook (par exemple, les threads créés par des DLL auxiliaires chargées auparavant) ;
  - les threads créés à distance par un autre processus (par exemple, `CreateRemoteThread` externe) ou par d’autres mécanismes (certains threads système et de pool créés par le noyau) ;
  - les threads créés en contournant `ntdll!NtCreateThreadEx` (par exemple, des appels système directs).
- Tant que le processus est suspendu avant l’installation du hook, l’application ne peut pas créer de nouveaux threads, car son thread principal ne s’exécute pas.
- Les **applications protégées et celles avec protection contre la triche**, les processus démarrés en tant qu’administrateur lorsque le lanceur n’est pas élevé, et les applications qui bloquent `CreateRemoteThread` ou des DLL tierces ne peuvent pas recevoir de limite de threads. Le lanceur signale une erreur et ne démarre pas l’application. L’agent ne peut pas appliquer l’affinité aux processus auxquels il ne peut pas accéder.
- **ARM64/ARM :** les limites de threads ne sont pas prises en charge et sont masquées (les DLL de hook sont compilées uniquement pour x86/x64). L’affinité CPU et les paramètres GPU peuvent encore être affichés selon les règles générales, mais aucun hook n’est injecté.
- **Délai de l’agent :** les nouveaux processus sont interrogés toutes les 80 ms. Les processus de courte durée peuvent se terminer ou s’exécuter avant l’application du masque ; l’agent ne limite pas les nouveaux threads dans un processus déjà existant (le paramètre est l’affinité du processus). La réutilisation d’un PID entre deux instantanés est théoriquement possible (l’agent peut confondre un nouveau processus avec un PID connu et l’ignorer ; la fenêtre pratique est petite).
- **Groupes de processeurs multiples :** l’affinité CPU entre les groupes utilise des CPU sets (affinité souple, Windows 10 2004+) ; les systèmes avec un seul groupe (jusqu’à 64 processeurs logiques) utilisent un masque strict.
- **GPU :** le paramètre est destiné aux applications DirectX/DXGI et prend effet après le redémarrage de l’application ; il peut ne pas fonctionner pour d’autres API ou des processus en exécution. `SpecificAdapter` nécessite Windows 11 22H2+ ; sur les systèmes plus anciens, seules **Par défaut**, **Économie d’énergie** et **Hautes performances** restent disponibles.
- **Extension du shell :** l’onglet n’est affiché que pour un seul `.exe` ou `.lnk` sélectionné ciblant un `.exe`. Pour un raccourci, la cible est résolue à l’ouverture de Propriétés ; si la cible est indisponible, l’onglet n’est pas ajouté.
- Pour les raccourcis, le mode d’affichage de la fenêtre (`ShowCommand`) est lu, mais n’est pas utilisé par le lanceur.
- Les paramètres s’appliquent au chemin complet du `.exe`. Le renommage ou le déplacement d’un fichier nécessite de reconfigurer les options ; les anciennes valeurs du registre restent associées à l’ancien chemin.
- L’installation et l’enregistrement sont par utilisateur ; les autres comptes doivent installer l’extension séparément.

## Journalisation et débogage

- `DEVICE_AFFINITY_LOG=<file path>` active les lignes de diagnostic (UTF-8) dans le fichier spécifié. La balise de ligne identifie le composant : `agent`, `launcher`, `hook` ou `page`. Définissez la variable dans l’environnement du processus lancé (agent, lanceur, aperçu ou Explorer).
- `DEVICE_AFFINITY_NO_UI=1` — en Debug, le lanceur n’affiche pas de `MessageBox` en cas d’erreur (utilisé par les tests) ; cette variable de test n’est pas compilée en Release.
- Options du lanceur :
  - `--wait` — attend l’application et retourne son code de sortie ;
  - `--quiet` — supprime les fenêtres d’erreur et la sortie stderr (le code d’erreur est toujours retourné) ;
  - `--help` — affiche l’aide.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` ouvre la page dans un processus séparé. `--cpu-demo` est réservé à Debug et substitue une topologie CPU synthétique (un processeur P+E, deux processeurs CPU0/CPU1 ou de nombreux cœurs) pour vérifier le regroupement, les étiquettes `CPU<N>` et le défilement.

## Compilation, installation et tests

Consultez **[BUILDING.md](BUILDING.md)** pour les prérequis, les compilations Release et Debug, les paramètres d’installation/désinstallation, l’enregistrement du registre et les commandes complètes de test.

## Structure du projet

```text
CMakeLists.txt              configuration de compilation x64/x86 et version 1.0.0
VERSION                     version actuelle (1.0.0)
build.ps1                   compilation ; tests et sonde réservés à Debug
install.ps1                 installation/suppression par utilisateur
scripts/integration-test.ps1 tests d’intégration
scripts/build-standalone.ps1 compile le programme d’installation SFX x86 autonome
scripts/standalone-*         bascule intégrée et lanceur PowerShell natif
dist/                       binaires prêts à l’emploi (créés par build.ps1)
artifacts/                  sortie SFX autonome (DeviceAffinitySetup.exe)
docs/screenshots/           captures d’écran de la page de propriétés
src/
  common/                   erreurs, console, journal, registre, chaînes, environnement, types
  core/                     topologie CPU, GPU/DXGI, préférences GPU, paramètres,
                            affinité du processus, condition de capacité
  hook/                     HookMain.cpp — DLL de hook NtCreateThreadEx
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — lanceur et analyse des raccourcis
  agent/                    AgentMain.cpp — agent en arrière-plan
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — hôte d’aperçu autonome de la page
  probe/                    ProbeMain.cpp — sonde de test (réservée à Debug)
tests/
  TestMain.cpp              tests unitaires principaux
  ShellSmokeTests.cpp       tests de fumée du serveur COM et de la page de propriétés
third_party/minhook/        MinHook intégré (BSD-2-Clause)
third_party/7zip/           hôte SFX x86 7-Zip et mention de domaine public
```

## Composants tiers

- [MinHook](https://github.com/TsudaKageyu/minhook) — bibliothèque d’interception de fonctions, licence BSD-2-Clause (voir `third_party/minhook/LICENSE.txt`). Utilisée uniquement dans les DLL de hook.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — hôte d’auto-extraction x86 `7zSD.sfx` pour le programme d’installation autonome facultatif, placé dans le domaine public par Igor Pavlov. Le manifeste DeviceAffinity `asInvoker` et les scripts sont distincts ; voir `third_party/7zip/`.

## Licence et attribution

DeviceAffinity est distribué sous la **licence MIT** ; voir [LICENSE](LICENSE).

Le code du projet a été généré avec **DeepSeek V4.1 Flash 1214** et **NemoChonk Nano 95B**. Voir [NOTICE.md](NOTICE.md) pour l’attribution et les mentions des composants tiers.
