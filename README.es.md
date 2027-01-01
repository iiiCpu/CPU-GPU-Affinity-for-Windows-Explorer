# Extensión de afinidad de CPU y GPU para el Explorador de Windows

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Versión 1.0.0**

DeviceAffinity es una extensión del shell de Windows por usuario (extensión de hoja de propiedades) que añade una pestaña **Afinidad de dispositivo** a la ventana Propiedades de los archivos ejecutables y de los accesos directos. Para cada aplicación, puede:

- seleccionar los CPU lógicos en los que la aplicación puede ejecutarse (afinidad de CPU);
- establecer un número máximo de subprocesos del proceso (límite de subprocesos);
- elegir un procesador gráfico (GPU) preferido para el renderizado.

La extensión también ofrece un comando opcional del menú contextual **Ejecutar con afinidad de dispositivo** para archivos `.exe` y accesos directos. Un agente en segundo plano puede aplicar automáticamente la afinidad de CPU guardada a los procesos nuevos.

Todo funciona **por usuario**, sin derechos de administrador: los archivos se instalan en el perfil del usuario y el registro se escribe en `HKEY_CURRENT_USER\Software\Classes`.

## Capturas de pantalla

![Página de propiedades de DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Funciones y disponibilidad

La pestaña y sus secciones individuales solo se muestran cuando el sistema operativo y el hardware son compatibles con la función:

| Función | Requisitos |
|---|---|
| Afinidad de CPU (`cpuAffinity`) | Windows 7 (6.1) o posterior **y** más de un procesador lógico |
| Límite de subprocesos (`threadLimit`) | Compatibilidad con afinidad de CPU, una arquitectura de proceso x86/x64 (no ARM/ARM64) **y** la opción del instalador `-ThreadLimit` (alias `-EnableThreadLimit`) habilitada |
| Preferencia de GPU (`gpuPreference`) | Windows 10 1803 (10.0.17134) o posterior **y** al menos dos GPU de hardware |
| GPU específica (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) o posterior, y la opción `SpecificGPUOptionApplicable` permitida |

- Si no hay ninguna función disponible, la pestaña no se añade a Propiedades.
- Las secciones no disponibles se ocultan y las restantes se desplazan hacia arriba; el pie de página solo describe los ajustes disponibles.
- Las GPU de hardware se enumeran a través de DXGI (`CreateDXGIFactory1`/`EnumAdapters1`). Los adaptadores de software, como Microsoft Basic Render Driver, se excluyen. Las opciones de GPU específica se deduplican por `VendorId&DeviceId&SubSysId`.
- `SpecificGPUOptionApplicable` se lee como `REG_DWORD` desde `HKLM\Software\Microsoft\DirectX\GraphicsSettings` y luego desde `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. Si ninguno de los valores existe, la opción se considera permitida, sujeto al umbral de compilación 22621.
- La sección de límite de subprocesos está **deshabilitada de forma predeterminada**. El verbo del menú contextual `DeviceAffinityLaunch` se registra para `exefile` y `lnkfile` solo cuando la opción del instalador está habilitada. El lanzador también respeta esta opción guardada, por lo que se ignora un límite de subprocesos guardado anteriormente mientras esté deshabilitada.

## Componentes

| Componente | Finalidad |
|---|---|
| `DeviceAffinityShell.dll` | Servidor de extensión de shell COM (`IShellExtInit` + `IShellPropSheetExt`) que proporciona la pestaña Afinidad de dispositivo |
| `DeviceAffinityLauncher.exe` | Lanzador x64 para destinos `.exe`/`.lnk`, que aplica la afinidad de CPU y, cuando está habilitado, el límite de subprocesos (incluida la limitación basada en hooks) |
| `DeviceAffinityLauncher32.exe` | Lanzador de 32 bits; el lanzador x64 delega los destinos x86 con límite de subprocesos a este ejecutable |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | DLL de hook x64/x86 que utilizan un hook en línea de `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | Agente en segundo plano x64 que aplica la afinidad de CPU guardada a los procesos nuevos |
| `DeviceAffinityPagePreview.exe` | Vista previa independiente de la página de propiedades, sin Explorer; `--cpu-demo` solo está disponible en Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Utilidades auxiliares de pruebas de integración (solo en Debug) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Pruebas unitarias principales y pruebas de humo del shell (solo en Debug) |

## Inicio rápido

Las instrucciones de compilación, instalación, desinstalación y prueba están en **[BUILDING.md](BUILDING.md)**.
Para un instalador x86 autocontenido que ofrezca instalación o desinstalación por usuario con cuadros de diálogo de confirmación, compile `artifacts\DeviceAffinitySetup.exe` usando `scripts\build-standalone.ps1` como se describe allí. No se requieren derechos de administrador.

Después de la instalación, abra la ventana Propiedades de un archivo `.exe` o de un acceso directo a él y seleccione **Afinidad de dispositivo**. La página tiene el tamaño estándar de página de propiedades de archivos (356×447 px a 96 DPI; 203×238 DLU), por lo que añadir la pestaña no amplía la ventana Propiedades.

## Uso

### Pestaña Afinidad de dispositivo

1. **Afinidad de CPU**
   - Cada paquete de procesador físico se muestra como un bloque independiente con una casilla de verificación de grupo y una etiqueta `CPU0`, `CPU1`, …. En un equipo con un solo paquete, todos los procesadores lógicos pertenecen a `CPU0`.
   - Los procesadores lógicos se muestran como mosaicos de casillas de verificación sin etiquetas de texto. Los identificadores `CPU<N>`, `P<N>`/`E<N>` y `T<M>`, junto con los números reales de procesador lógico de Windows, están disponibles en la información emergente.
   - Los núcleos se agrupan por clase de eficiencia: los núcleos de rendimiento (P) usan un borde rojo apagado y los de eficiencia (E), un borde verde apagado. Sin núcleos híbridos, solo se muestra el grupo P.
   - Los subprocesos SMT de un núcleo se muestran como una pareja vertical. La casilla del grupo recorre todos los subprocesos, los impares, los pares y ninguno para núcleos P con SMT; para los demás grupos, simplemente selecciona o deselecciona el grupo.
   - Las casillas de subprocesos individuales y las casillas de procesador/grupo admiten la navegación con teclado (teclas de flecha y Espacio).
   - El diseño se adapta al ancho disponible, preferiendo filas simétricas. Hay una barra de desplazamiento vertical y la rueda del ratón disponibles cuando el contenido no cabe verticalmente.
   - Seleccionar todos los procesadores significa no imponer ninguna restricción de afinidad. Al aplicar la página se rechaza deseleccionar todos los procesadores; seleccione al menos uno.
2. **Límite de subprocesos del proceso** (solo cuando está habilitado durante la instalación)
   - Introduzca un valor de 1 a 4096. Un campo vacío o `0` significa sin límite.
   - Los valores no válidos y los superiores a 4096 se rechazan con un mensaje de error.
   - El límite se aplica solo cuando el proceso se inicia a través de `DeviceAffinityLauncher.exe`, incluido el comando opcional del menú contextual.
3. **Procesador gráfico preferido**
   - Las opciones incluyen **Predeterminado (Windows decide)**, **Ahorro de energía**, **Alto rendimiento** y, en sistemas compatibles, nombres de adaptadores específicos.
   - Si un adaptador específico guardado ya no está presente, se selecciona **Predeterminado**.

El pie de página explica cuándo se aplican los ajustes. Con el agente en ejecución, los procesos nuevos reciben afinidad de CPU automáticamente y el límite de subprocesos se aplica solo a través del lanzador/el menú contextual. Sin el agente, los ajustes deben aplicarse iniciando a través del lanzador. Las preferencias de GPU las aplica Windows después de reiniciar la aplicación para aplicaciones DirectX.

Los ajustes se guardan mediante **Aceptar**/**Aplicar** usando el mecanismo estándar `PSN_APPLY`.

### Menú contextual y lanzador

Cuando se instala con `-ThreadLimit`, el comando **Ejecutar con afinidad de dispositivo** inicia:

```text
DeviceAffinityLauncher.exe "<target>"
```

El lanzador:

- resuelve los destinos `.lnk`, los argumentos, el directorio de trabajo y el comando de visualización a través de `IShellLinkW`/`IPersistFile`;
- lee los ajustes guardados para la ruta completa del ejecutable de destino;
- pasa argumentos adicionales de línea de comandos después de la ruta de destino a la aplicación;
- aplica la afinidad de CPU inmediatamente a un proceso suspendido;
- aplica el límite de subprocesos solo cuando la opción guardada del instalador está habilitada.

## Idiomas

La interfaz utiliza catálogos de traducción; las cadenas de origen en el código permanecen en ruso. Los idiomas compatibles son **inglés, ruso, ucraniano, alemán, francés, español, italiano, portugués, polaco, neerlandés, chino simplificado, japonés y coreano** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). El inglés es la alternativa de respaldo.

Orden de selección del idioma:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, etc.; se aceptan códigos cortos y nombres de cultura de Windows/BCP-47);
2. el idioma de interfaz de Windows (`GetUserDefaultUILanguage`);
3. inglés si el idioma no es compatible o falta una traducción.

El título de la pestaña, los controles de la página, los botones estándar de hoja de propiedades, la información emergente de CPU, las explicaciones del pie de página, los mensajes de validación, la ayuda de vista previa y el título del menú contextual tienen traducciones nativas. Las rutas dinámicas, los nombres de archivo, los nombres de GPU y los nombres de procesador se conservan. Los mensajes técnicos del lanzador, del registro y de inyección de DLL utilizan como alternativa el catálogo completo en inglés. Los registros de diagnóstico conservan los mensajes técnicos originales para que la DLL de hook no dependa de `user32` dentro del proceso de destino.

La instalación utiliza el mismo LANGID de Win32 y la sustitución `DEVICE_AFFINITY_LANG`, por lo que registra el título del menú contextual en el idioma seleccionado. Vuelva a ejecutar el instalador después de cambiar el idioma de Windows o la sustitución para actualizar el título registrado. `build.ps1` imprime sus mensajes auxiliares en inglés.

## Formatos del registro

### Ajustes de la aplicación: `HKCU\Software\DeviceAffinity\Applications`

- Nombre del valor: la ruta completa al archivo `.exe`, tal como la devuelve la canonicalización de rutas.
- Tipo: `REG_SZ`.
- Formato: una secuencia de tokens `key=value;` con punto y coma final:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Significado |
|---|---|
| `v` | Versión del formato; solo se admite `1`. Cualquier otro valor invalida la entrada. |
| `affinity` | Afinidad de CPU como `group:mask` para cada grupo de procesadores. El grupo está en decimal y la máscara contiene hasta 16 dígitos hexadecimales (64 bits). Varios grupos se separan por `;` (al analizarse, también se acepta `,`), por ejemplo `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Límite de subprocesos, un número entero de 1 a 4096. `0` o un token ausente significa sin límite. |

Reglas:

- Un valor ausente o la ausencia de ambos tokens `affinity` y `threads` significa configuración predeterminada.
- Guardar la configuración predeterminada (todos los procesadores seleccionados y sin límite) elimina el valor.
- Los bits de procesadores lógicos inexistentes se descartan; seleccionar todos los procesadores de todos los grupos se trata como ausencia de restricción de afinidad.
- `threads=0` se trata como sin límite.
- Un valor mal formado o una versión `v` desconocida se trata como configuración predeterminada; la página y el lanzador siguen funcionando.
- Los tokens desconocidos se ignoran.

### Opciones del instalador: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` habilita la sección de límite de subprocesos y el verbo del menú contextual, mientras que un valor ausente o `0` los deshabilita.
- La instalación sin `-ThreadLimit` escribe `0` y elimina un verbo del menú contextual dejado por una instalación anterior.
- La desinstalación elimina solo esta opción del instalador; se conservan la configuración de las aplicaciones y las preferencias de GPU.

### Preferencia de GPU: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

Esta es la clave oficial de configuración gráfica de Windows por usuario. El nombre del valor es la ruta completa al archivo `.exe` y el tipo es `REG_SZ`. La extensión solo cambia los tokens `GpuPreference` y `SpecificAdapter` y conserva los demás tokens (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...`, etc.) en su orden original.

| Opción de la interfaz | Valor escrito |
|---|---|
| Predeterminado (Windows decide) | Elimina `GpuPreference` y `SpecificAdapter`; elimina todo el valor si no quedan otros tokens |
| Ahorro de energía | `GpuPreference=1;` |
| Alto rendimiento | `GpuPreference=2;` |
| GPU específica | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Un ID de adaptador específico se forma a partir de `DXGI_ADAPTER_DESC1` como `VendorId:04X&DeviceId:04X&SubSysId:08X` (por ejemplo, `1002&164E&00000000`), en mayúsculas. `GpuPreference=1073741824` (`0x40000000`) marca una opción de adaptador específico usada por Windows 11 22H2 y posteriores. Al leer, también se admite `GpuPreference=0;` (predeterminado).

## Cómo se aplican los ajustes

### Afinidad de CPU

**Agente en segundo plano** (`DeviceAffinityAgent.exe`):

- se inicia al iniciar sesión del usuario a través de `HKCU\...\Run` (o manualmente);
- permite una sola instancia usando el mutex `Local\DeviceAffinityAgent`; sale inmediatamente si la afinidad de CPU no está disponible;
- registra los PID existentes al inicio y **nunca modifica los procesos ya en ejecución**;
- sondea los procesos cada 80 ms (Toolhelp) y, para PID nuevos, los abre con `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, lee la ruta completa de la imagen y aplica la afinidad guardada si existe;
- usa `SetProcessAffinityMask` cuando la selección está en un único grupo de procesadores y coincide con el grupo del proceso; en caso contrario, usa conjuntos de CPU (`SetProcessDefaultCpuSets` para el proceso y `SetThreadSelectedCpuSets` para los subprocesos existentes, con los subprocesos nuevos heredando el conjunto del proceso). Los conjuntos de CPU requieren Windows 10 2004 o posterior;
- omite silenciosamente los procesos a los que no puede acceder (procesos del sistema, protegidos o elevados); los errores se escriben en el archivo de registro cuando el registro de diagnóstico está habilitado.

**Lanzador** (`DeviceAffinityLauncher.exe`):

- aplica la afinidad de CPU inmediatamente a un proceso suspendido antes de que se ejecute su código (y al subproceso principal cuando se usan conjuntos de CPU), de modo que la restricción se aplique desde el primer instante y no requiera el agente;
- admite aplicaciones de 32 bits sin delegación para la afinidad.

### Límite de subprocesos

Un límite de subprocesos se aplica solo cuando el proceso se inicia a través del lanzador y la opción guardada del instalador está habilitada.

1. El lanzador lee los ajustes del destino. Si `threadLimit` está disponible y se ha establecido un límite, hace lo siguiente:
   - comprueba la arquitectura PE del destino;
   - delega los destinos x86 en x64 a `DeviceAffinityLauncher32.exe` con los mismos argumentos (el lanzador de 32 bits y `DeviceAffinityHook32.dll` deben estar junto a él);
   - para destinos x64 (o un lanzador de 32 bits que se dirija a x86), comprueba si hay un `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` correspondiente junto a sí mismo.
2. El destino se crea suspendido (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) con su propio bloque de entorno ordenado más `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. Si está configurada, se aplica la afinidad de CPU al proceso suspendido.
4. El lanzador crea un evento de preparación único para cada inicio, `Local\DeviceAffinityHookReady_<GUID>`, transmite su nombre al proceso de destino mediante `DEVICE_AFFINITY_HOOK_READY_EVENT` y rechaza un evento que ya existe. Después inyecta una llamada a `LoadLibraryW("<hook DLL path>")` usando `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. El éxito requiere tanto un código de retorno no nulo del subproceso como el evento de preparación.
5. La DLL de hook lee `DEVICE_AFFINITY_THREAD_LIMIT` en `DllMain(PROCESS_ATTACH)`, comprueba el límite, instala un hook de MinHook de `ntdll!NtCreateThreadEx` y solo señaliza la preparación después de habilitar correctamente el hook.
6. Si la inyección, la carga de la DLL o la instalación del hook falla, el lanzador termina el proceso suspendido y informa de un error — **la aplicación no se ejecuta sin el límite solicitado**. Si el hook falla dentro de la DLL, no se señaliza la preparación y el lanzador se agota después de 1.5 segundos.
7. Después de instalar correctamente el hook, se reanuda el subproceso principal.

El hook de `NtCreateThreadEx`:

- mantiene un contador atómico (`InterlockedCompareExchange`), inicialmente 1 para el subproceso principal;
- reserva un espacio antes de llamar a la función original; si `counter >= limit`, devuelve `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` informa del error 565);
- libera la reserva si la llamada original falla;
- Envuelve la función de inicio de cada subproceso nuevo y libera la reserva del contador en `__finally`, tanto en retornos normales como durante el unwinding de SEH;
- Llama a `DisableThreadLibraryCalls`, porque ya no se necesitan notificaciones de salida de subprocesos.

El mismo máximo de `4096` lo utilizan la interfaz, el analizador de ajustes, el lanzador y la DLL de hook.

### Preferencia de GPU

La extensión solo escribe o elimina `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows decide cuándo aplicar la preferencia: en el próximo inicio de la aplicación y solo para aplicaciones que utilizan DirectX/DXGI (configuración gráfica de Windows). Es posible que no afecte a OpenGL/Vulkan u otras API y no se aplica inmediatamente a un proceso ya en ejecución.

## Limitaciones y comportamiento conocido

- **Límite de subprocesos**: se aplica solo a los procesos iniciados a través de `DeviceAffinityLauncher.exe` (el menú contextual opcional o la línea de comandos directa). El agente en segundo plano no aplica límites de subprocesos.
- Solo se intercepta `NtCreateThreadEx` dentro del proceso de destino. No se cuentan:
  - los subprocesos creados antes de que se cargue la DLL de hook (por ejemplo, subprocesos creados por DLL auxiliares cargadas anteriormente);
  - los subprocesos creados de forma remota por otro proceso (por ejemplo, `CreateRemoteThread` externo) o mediante otros mecanismos (algunos subprocesos del sistema y del grupo creados por el kernel);
  - los subprocesos creados eludiendo `ntdll!NtCreateThreadEx` (por ejemplo, llamadas al sistema directas).
- Mientras el proceso está suspendido antes de instalar el hook, la aplicación no puede crear subprocesos nuevos porque su subproceso principal no se está ejecutando.
- **Aplicaciones protegidas y con protección antide trampa**, los procesos iniciados como administrador cuando el lanzador no está elevado y las aplicaciones que bloquean `CreateRemoteThread` o DLL de terceros no pueden recibir un límite de subprocesos. El lanzador informa de un error y no inicia la aplicación. El agente no puede aplicar afinidad a los procesos a los que no puede acceder.
- **ARM64/ARM:** los límites de subprocesos no son compatibles y se ocultan (las DLL de hook solo se compilan para x86/x64). La afinidad de CPU y los ajustes de GPU pueden seguir mostrándose según las reglas generales, pero no se inyecta ningún hook.
- **Retardo del agente:** los procesos nuevos se sondean cada 80 ms. Los procesos de corta duración pueden terminar o ejecutarse antes de que se aplique la máscara; el agente no limita los subprocesos nuevos en un proceso ya existente (el ajuste es de afinidad de proceso). Es teóricamente posible reutilizar un PID entre instantáneas (el agente puede confundir un proceso nuevo con un PID conocido y omitirlo; la ventana práctica es pequeña).
- **Varios grupos de procesadores:** la afinidad de CPU entre grupos usa conjuntos de CPU (afinidad flexible, Windows 10 2004+); los sistemas con un solo grupo (hasta 64 procesadores lógicos) usan una máscara fija.
- **GPU:** el ajuste está destinado a aplicaciones DirectX/DXGI y surte efecto después de reiniciar la aplicación; es posible que no funcione para otras API o procesos en ejecución. `SpecificAdapter` requiere Windows 11 22H2+; en sistemas anteriores solo siguen disponibles Predeterminado, Ahorro de energía y Alto rendimiento.
- **Extensión de shell:** la pestaña solo se muestra para un único `.exe` o `.lnk` seleccionado que apunte a un `.exe`. Para un acceso directo, el destino se resuelve al abrir Propiedades; si el destino no está disponible, no se añade la pestaña.
- Para accesos directos, se lee el modo de visualización de la ventana (`ShowCommand`), pero el lanzador no lo utiliza.
- Los ajustes se aplican a la ruta completa del `.exe`. Cambiar el nombre o mover un archivo requiere volver a establecer las opciones; los valores antiguos del registro permanecen asociados a la ruta antigua.
- La instalación y el registro son por usuario; otras cuentas deben instalar por separado la extensión.

## Registro de diagnóstico y depuración

- `DEVICE_AFFINITY_LOG=<file path>` habilita líneas de diagnóstico (UTF-8) en el archivo indicado. La etiqueta de la línea identifica el componente: `agent`, `launcher`, `hook` o `page`. Establezca la variable en el entorno del proceso iniciado (agente, lanzador, vista previa o Explorador).
- `DEVICE_AFFINITY_NO_UI=1` — en Debug, el lanzador no muestra un `MessageBox` ante errores (usado por las pruebas); esta variable de prueba no se compila en Release.
- Opciones del lanzador:
  - `--wait` — espera a la aplicación y devuelve su código de salida;
  - `--quiet` — suprime las ventanas de error y la salida de stderr (aún se devuelve el código de error);
  - `--help` — muestra la ayuda.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` abre la página en un proceso independiente. `--cpu-demo` es exclusivo de Debug y sustituye una topología de CPU sintética (un procesador P+E, dos procesadores CPU0/CPU1 o muchos núcleos) para comprobar la agrupación, las etiquetas `CPU<N>` y el desplazamiento.

## Compilación, instalación y pruebas

Véase **[BUILDING.md](BUILDING.md)** para los requisitos previos, las compilaciones Release y Debug, los parámetros de instalación/desinstalación, el registro y los comandos completos de prueba.

## Estructura del proyecto

```text
CMakeLists.txt              configuración de compilación x64/x86 y versión 1.0.0
VERSION                     versión actual (1.0.0)
build.ps1                   compilación; pruebas y sonda solo en Debug
install.ps1                 instalación/eliminación por usuario
scripts/integration-test.ps1 pruebas de integración
scripts/build-standalone.ps1 compilación del instalador SFX x86 independiente
scripts/standalone-*         opción integrada y lanzador de PowerShell nativo
dist/                       binarios listos (creados por build.ps1)
artifacts/                  salida SFX independiente (DeviceAffinitySetup.exe)
docs/screenshots/           capturas de pantalla de la página de propiedades
src/
  common/                   errores, consola, registro, cadenas, entorno, tipos
  core/                     topología de CPU, GPU/DXGI, preferencias de GPU, ajustes,
                            afinidad de procesos, control de capacidades
  hook/                     HookMain.cpp — DLL de hook de NtCreateThreadEx
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — lanzador y análisis de accesos directos
  agent/                    AgentMain.cpp — agente en segundo plano
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — host independiente de vista previa de la página
  probe/                    ProbeMain.cpp — sonda de pruebas (solo Debug)
tests/
  TestMain.cpp              pruebas unitarias principales
  ShellSmokeTests.cpp       pruebas de humo del servidor COM y de la página de propiedades
third_party/minhook/        MinHook incluido (BSD-2-Clause)
third_party/7zip/           host SFX x86 de 7-Zip y aviso de dominio público
```

## Componentes de terceros

- [MinHook](https://github.com/TsudaKageyu/minhook) — biblioteca de interceptación de funciones, licencia BSD-2-Clause (véanse `third_party/minhook/LICENSE.txt`). Se utiliza solo en las DLL de hook.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — host autoextraíble x86 `7zSD.sfx` para el instalador independiente opcional, colocado en dominio público por Igor Pavlov. El manifiesto `asInvoker` y los scripts de DeviceAffinity son independientes; véase `third_party/7zip/`.

## Licencia y atribución

DeviceAffinity se distribuye bajo la **Licencia MIT**; véase [LICENSE](LICENSE).

El código del proyecto se generó con **DeepSeek V4.1 Flash 1214** y **NemoChonk Nano 95B**. Véase [NOTICE.md](NOTICE.md) para la atribución y los avisos de componentes de terceros.
