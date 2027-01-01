# Extensão de afinidade de CPU e GPU para o Windows Explorer

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Versão 1.0.0**

DeviceAffinity é uma extensão de shell do Windows por usuário (extensão de página de propriedades) que adiciona uma guia **Afinidade de dispositivo** à janela Propriedades para arquivos executáveis e atalhos. Para cada aplicativo, você pode:

- selecionar as CPUs lógicas nas quais o aplicativo pode ser executado (afinidade de CPU);
- definir um número máximo de threads do processo (limite de threads);
- escolher o processador gráfico (GPU) preferencial para renderização.

A extensão também oferece um comando opcional de menu de contexto **Executar com afinidade de dispositivo** para arquivos `.exe` e atalhos. Um agente em segundo plano pode aplicar automaticamente a afinidade de CPU salva a novos processos.

Tudo funciona **por usuário**, sem direitos de administrador: os arquivos são instalados no perfil do usuário e o registro é gravado em `HKEY_CURRENT_USER\Software\Classes`.

## Capturas de tela

![Página de propriedades do DeviceAffinity](docs/screenshots/device-affinity-page-en.png)

## Recursos e disponibilidade

A guia e suas seções individuais são exibidas somente quando o SO e o hardware oferece suporte ao recurso:

| Recurso | Requisitos |
|---|---|
| Afinidade de CPU (`cpuAffinity`) | Windows 7 (6.1) ou posterior **e** mais de um processador lógico |
| Limite de threads (`threadLimit`) | Suporte a afinidade de CPU, arquitetura de processo x86/x64 (não ARM/ARM64), **e** opção do instalador `-ThreadLimit` (apelido `-EnableThreadLimit`) habilitada |
| Preferência de GPU (`gpuPreference`) | Windows 10 1803 (10.0.17134) ou posterior **e** pelo menos duas GPUs de hardware |
| GPU específica (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) ou posterior, e opção `SpecificGPUOptionApplicable` permitida |

- Se nenhum recurso estiver disponível, a guia não será adicionada às Propriedades.
- Seções indisponíveis são ocultadas e as demais seções sobem; o rodapé descreve somente configurações disponíveis.
- GPUs de hardware são enumeradas por meio do DXGI (`CreateDXGIFactory1`/`EnumAdapters1`). Adaptadores de software, como o Microsoft Basic Render Driver, são excluídos. As opções de GPU específica são desduplicadas por `VendorId&DeviceId&SubSysId`.
- A opção `SpecificGPUOptionApplicable` é lida como um `REG_DWORD` de `HKLM\Software\Microsoft\DirectX\GraphicsSettings`, e depois de `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. Se nenhum dos valores existir, a opção é considerada permitida, sujeita ao limiar da compilação 22621.
- A seção de limite de threads é **desabilitada por padrão**. O verbo de menu de contexto `DeviceAffinityLaunch` é registrado para `exefile` e `lnkfile` somente quando a opção do instalador está habilitada. O inicializador também respeita essa opção salva, portanto, um limite de threads salvo anteriormente é ignorado enquanto ela estiver desabilitada.

## Componentes

| Componente | Finalidade |
|---|---|
| `DeviceAffinityShell.dll` | Servidor de extensão de shell COM (`IShellExtInit` + `IShellPropSheetExt`) que fornece a guia de afinidade de dispositivo |
| `DeviceAffinityLauncher.exe` | Inicializador x64 para destinos `.exe`/`.lnk`, aplica afinidade de CPU e, quando habilitado, o limite de threads (incluindo limitação baseada em hook) |
| `DeviceAffinityLauncher32.exe` | Inicializador de 32 bits; o inicializador x64 delega destinos x86 com limite de threads a este executável |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | DLLs de hook x64/x86 que usam um hook inline de `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | Agente em segundo plano x64 que aplica afinidade de CPU salva a novos processos |
| `DeviceAffinityPagePreview.exe` | Visualização independente da página de propriedades, sem o Explorer; `--cpu-demo` está disponível somente no Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Utilitários auxiliares de testes de integração (somente Debug) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Testes unitários principais e testes de fumaça do shell (somente Debug) |

## Início rápido

As instruções de compilação, instalação, desinstalação e testes estão em **[BUILDING.md](BUILDING.md)**.
Para um instalador x86 único e autossuficiente que oferece instalação ou desinstalação por usuário com
caixas de diálogo de confirmação, compile `artifacts\DeviceAffinitySetup.exe` usando
`scripts\build-standalone.ps1`, conforme descrito ali. Não são necessários direitos de administrador.

Após a instalação, abra a janela Propriedades de um arquivo `.exe` ou de um atalho para um e selecione **Afinidade de dispositivo**. A página tem o tamanho padrão de página de propriedades de arquivo (356×447 px a 96 DPI; 203×238 DLU), portanto, adicionar a guia não aumenta a janela Propriedades.

## Uso

### Guia de afinidade de dispositivo

1. **Afinidade de CPU**
   - Cada pacote de processador físico é exibido em um bloco separado, com uma caixa de seleção de grupo e um rótulo `CPU0`, `CPU1`, … . Em um computador com um único pacote, todos os processadores lógicos pertencem a `CPU0`.
   - Os processadores lógicos são exibidos como azulejos de caixa de seleção, sem rótulos de texto. Os identificadores `CPU<N>`, `P<N>`/`E<N>` e `T<M>`, juntamente com os números reais de processadores lógicos do Windows, estão disponíveis nas dicas de ferramenta.
   - Os núcleos são agrupados por classe de eficiência: núcleos de desempenho (P) usam uma borda vermelho apagada e núcleos de eficiência (E) usam uma borda verde apagada. Sem núcleos híbridos, somente o grupo P é exibido.
   - As threads SMT em um núcleo são exibidas como um par vertical. A caixa de seleção do grupo passa por todas as threads, threads ímpares, threads pares e nenhuma para núcleos P com SMT; para os demais grupos, ela simplesmente seleciona ou limpa o grupo.
   - As caixas de seleção de threads individuais e as caixas de seleção de processador/grupo oferecem navegação por teclado (setas e Espaço).
   - O layout se adapta à largura disponível, preferindo linhas simétricas. Quando o conteúdo não cabe na vertical, são disponíveis uma barra de rolagem vertical e a roda do mouse.
   - Selecionar todos os processadores significa nenhuma restrição de afinidade. Limpar todos os processadores é rejeitado ao aplicar a página; selecione pelo menos um processador.
2. **Limite de threads do processo** (somente quando habilitado na instalação)
   - Insira um valor de 1 a 4096. Um campo vazio ou `0` significa sem limite.
   - Valores inválidos e valores acima de 4096 são rejeitados com uma mensagem de erro.
   - O limite se aplica somente quando o processo é iniciado por meio de `DeviceAffinityLauncher.exe`, incluindo o comando opcional de menu de contexto.
3. **Processador gráfico preferencial**
   - A escolha inclui **Padrão (o Windows decide)**, **Economia de energia**, **Alto desempenho** e, em sistemas suportados, nomes de adaptadores específicos.
   - Se um adaptador específico salvo não estiver mais presente, **Padrão** será selecionado.

O rodapé explica quando as configurações são aplicadas. Com o agente em execução, novos processos recebem afinidade de CPU automaticamente e o limite de threads se aplica somente pelo inicializador/menu de contexto. Sem o agente, as configurações devem ser aplicadas inicializando por meio do inicializador. As preferências de GPU são aplicadas pelo Windows após o reinício do aplicativo para aplicativos DirectX.

As configurações são salvas por **OK**/**Aplicar** usando o mecanismo padrão `PSN_APPLY`.

### Menu de contexto e inicializador

Quando instalado com `-ThreadLimit`, o comando **Executar com afinidade de dispositivo** executa:

```text
DeviceAffinityLauncher.exe "<target>"
```

O inicializador:

- resolve destinos `.lnk`, argumentos, diretório de trabalho e comando de exibição por meio de `IShellLinkW`/`IPersistFile`;
- lê as configurações salvas para o caminho completo do executável de destino;
- passa argumentos adicionais da linha de comando após o caminho de destino ao aplicativo;
- aplica a afinidade de CPU imediatamente a um processo suspenso;
- aplica o limite de threads somente quando a opção salva do instalador está habilitada.

## Idiomas

A interface usa catálogos de tradução; as strings de origem no código permanecem em russo. Os idiomas compatíveis são **inglês, russo, ucraniano, alemão, francês, espanhol, italiano, português, polonês, holandês, chinês simplificado, japonês e coreano** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). O inglês é a opção de reserva.

Ordem de seleção de idioma:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, etc.; códigos curtos e nomes de cultura do Windows/BCP-47 são aceitos);
2. o idioma da interface do Windows (`GetUserDefaultUILanguage`);
3. inglês, se o idioma não for compatível ou uma tradução estiver ausente.

O título da guia, os controles da página, os botões padrão da página de propriedades, as dicas de ferramenta de CPU, as explicações do rodapé, as mensagens de validação, a ajuda da visualização e o título do menu de contexto têm traduções nativas. Caminhos dinámicos, nomes de arquivos, nomes de GPUs e nomes de processadores são preservados. Mensagens técnicas do inicializador, do registro e da injeção de DLL usam o catálogo completo em inglês como opção de reserva. Os logs de diagnóstico mantêm as mensagens técnicas originais para que a DLL de hook não dependa de `user32` dentro do processo de destino.

O instalador usa o mesmo LANGID do Win32 e a substituição `DEVICE_AFFINITY_LANG`, para registrar o título do menu de contexto no idioma selecionado. Execute o instalador novamente após alterar o idioma do Windows ou a substituição para atualizar o título registrado. `build.ps1` exibe suas mensagens auxiliares em inglês.

## Formatos de registro

### Configurações do aplicativo: `HKCU\Software\DeviceAffinity\Applications`

- Nome do valor: o caminho completo do arquivo `.exe`, conforme retornado pela canonicalização de caminho.
- Tipo: `REG_SZ`.
- Formato: uma sequência de tokens `key=value;`, com ponto e vírgula final:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Significado |
|---|---|
| `v` | Versão do formato; somente `1` é compatível. Qualquer outro valor invalida a entrada. |
| `affinity` | Afinidade de CPU como `group:mask` para cada grupo de processadores. O grupo é decimal e a máscara contém até 16 dígitos hexadecimais (64 bits). Vários grupos são separados por `;` (`,` também é aceito na análise), por exemplo `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Limite de threads, um número inteiro de 1 a 4096. `0` ou um token ausente significa sem limite. |

Regras:

- Um valor ausente ou a ausência dos tokens `affinity` e `threads` significa configurações padrão.
- Salvar as configurações padrão (todos os processadores selecionados e sem limite) remove o valor.
- Bits de processadores lógicos inexistentes são descartados; selecionar todos os processadores em todos os grupos é tratado como nenhuma restrição de afinidade.
- `threads=0` é tratado como sem limite.
- Um valor malformado ou uma versão `v` desconhecida é tratado como configurações padrão; a página e o inicializador continuam funcionando.
- Tokens desconhecidos são ignorados.

### Opções do instalador: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` habilita a seção de limite de threads e o verbo do menu de contexto, enquanto um valor ausente ou `0` os desabilita.
- A instalação sem `-ThreadLimit` grava `0` e remove um verbo de menu de contexto deixado por uma instalação anterior.
- A desinstalação remove somente esta opção do instalador; as configurações do aplicativo e as preferências de GPU são preservadas.

### Preferência de GPU: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

Esta é a chave oficial de configurações de gráficos do Windows por usuário. O nome do valor é o caminho completo do arquivo `.exe` e o tipo é `REG_SZ`. A extensão altera somente os tokens `GpuPreference` e `SpecificAdapter` e preserva os demais tokens (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...`, etc.) em sua ordem original.

| Escolha na interface | Valor gravado |
|---|---|
| Padrão (o Windows decide) | Remove `GpuPreference` e `SpecificAdapter`; remove o valor inteiro se não restar nenhum outro token |
| Economia de energia | `GpuPreference=1;` |
| Alto desempenho | `GpuPreference=2;` |
| GPU específica | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

Um ID de adaptador específico é formado a partir de `DXGI_ADAPTER_DESC1` como `VendorId:04X&DeviceId:04X&SubSysId:08X` (por exemplo, `1002&164E&00000000`), em maiúsculas. `GpuPreference=1073741824` (`0x40000000`) marca uma escolha de adaptador específico usada pelo Windows 11 22H2 e posteriores. Ao ler, `GpuPreference=0;` (padrão) também é compatível.

## Como as configurações são aplicadas

### Afinidade de CPU

**Agente em segundo plano** (`DeviceAffinityAgent.exe`):

- inicia no logon do usuário por meio de `HKCU\...\Run` (ou manualmente);
- permite apenas uma instância usando o mutex `Local\DeviceAffinityAgent`; sai imediatamente se a afinidade de CPU estiver indisponível;
- registra os PIDs existentes na inicialização e **nunca modifica processos já em execução**;
- verifica processos a cada 80 ms (Toolhelp) e, para novos PIDs, abre-os com `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, lê o caminho completo da imagem e aplica a afinidade salva, se houver;
- usa `SetProcessAffinityMask` quando a seleção está em um grupo de processadores e corresponde ao grupo do processo; caso contrário, usa conjuntos de CPU (`SetProcessDefaultCpuSets` para o processo e `SetThreadSelectedCpuSets` para threads existentes, com novas threads herdando o conjunto do processo). Conjuntos de CPU exigem Windows 10 2004 ou posterior;
- ignora silenciosamente processos aos quais não tem acesso (processos do sistema, protegidos ou elevados); os erros são gravados no log quando a gravação de log está habilitada.

**Inicializador** (`DeviceAffinityLauncher.exe`):

- aplica a afinidade de CPU imediatamente a um processo suspenso antes que seu código seja executado (e à thread principal quando conjuntos de CPU são usados), para que a restrição se aplique desde o primeiro instante e não requeira o agente;
- oferece suporte a aplicativos de 32 bits sem delegação para afinidade.

### Limite de threads

Um limite de threads é aplicado somente quando o processo é iniciado pelo inicializador e a opção salva do instalador está habilitada.

1. O inicializador lê as configurações do destino. Se `threadLimit` estiver disponível e um limite estiver definido, ele:
   - verifica a arquitetura PE do destino;
   - delega destinos x86 em x64 para `DeviceAffinityLauncher32.exe` com os mesmos argumentos (o inicializador de 32 bits e `DeviceAffinityHook32.dll` devem estar ao seu lado);
   - para destinos x64 (ou um inicializador de 32 bits voltado a x86), verifica se os correspondentes `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` estão ao seu lado.
2. O destino é criado suspenso (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) com seu próprio bloco de ambiente ordenado, mais `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. A afinidade de CPU é aplicada ao processo suspenso, se configurada.
4. O inicializador cria um evento de prontidão único por início, `Local\DeviceAffinityHookReady_<GUID>`, passa o nome para o processo de destino por meio de `DEVICE_AFFINITY_HOOK_READY_EVENT` e rejeita um evento que já existe. Em seguida, injeta uma chamada a `LoadLibraryW("<hook DLL path>")` usando `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. O sucesso exige tanto um código de retorno de thread diferente de zero quanto o evento de prontidão.
5. A DLL de hook lê `DEVICE_AFFINITY_THREAD_LIMIT` em `DllMain(PROCESS_ATTACH)`, verifica o limite, instala um hook MinHook de `ntdll!NtCreateThreadEx` e sinaliza a prontidão somente após o hook ser habilitado com sucesso.
6. Se a injeção, o carregamento da DLL ou a instalação do hook falhar, o inicializador encerra o processo suspenso e relata um erro — **o aplicativo não executa sem o limite solicitado**. Se o hook falhar dentro da DLL, a prontidão não será sinalizada e o inicializador terá timeout após 1.5 segundos.
7. Após a instalação bem-sucedida do hook, a thread principal é retomada.

O hook `NtCreateThreadEx`:

- mantém um contador atômico (`InterlockedCompareExchange`), inicialmente 1 para a thread principal;
- reserva um slot antes de chamar a função original; se `counter >= limit`, retorna `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` relata erro 565);
- libera a reserva se a chamada original falhar;
- Invoca a função de início de cada nova thread e libera a reserva do contador em `__finally`, tanto em retornos normais quanto em unwinding de SEH;
- Chama `DisableThreadLibraryCalls`, porque as notificações de saída de threads não são mais necessárias.

O mesmo máximo de `4096` é usado pela interface, pelo analisador de configurações, pelo inicializador e pela DLL de hook.

### Preferência de GPU

A extensão somente grava ou remove `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. O Windows decide quando aplicar a preferência: no próximo início do aplicativo e somente para aplicativos que usam DirectX/DXGI (configurações de gráficos do Windows). Pode não afetar OpenGL/Vulkan ou outras APIs e não é aplicada imediatamente a um processo já em execução.

## Limitações e comportamentos conhecidos

- **Limite de threads** se aplica somente a processos iniciados por `DeviceAffinityLauncher.exe` (menu de contexto opcional ou linha de comando direta). O agente em segundo plano não aplica limites de threads.
- Somente `NtCreateThreadEx` dentro do processo de destino é interceptado. Não são contados:
  - threads criadas antes do carregamento da DLL de hook (por exemplo, threads criadas por DLLs auxiliares carregadas anteriormente);
  - threads criadas remotamente por outro processo (por exemplo, `CreateRemoteThread` externo) ou por outros mecanismos (algumas threads do sistema e do pool criadas pelo kernel);
  - threads criadas contornando `ntdll!NtCreateThreadEx` (por exemplo, chamadas de sistema diretas).
- Enquanto o processo está suspenso antes da instalação do hook, o aplicativo não pode criar novas threads porque sua thread principal não está em execução.
- **Aplicativos protegidos e anti-trapaça**, processos iniciados como administrador quando o inicializador não tem elevação, e aplicativos que bloqueiam `CreateRemoteThread` ou DLLs de terceiros não podem receber limite de threads. O inicializador relata um erro e não inicia o aplicativo. O agente não pode aplicar afinidade a processos aos quais não tem acesso.
- **ARM64/ARM:** limites de threads não são compatíveis e são ocultados (as DLLs de hook são compiladas somente para x86/x64). A afinidade de CPU e as configurações de GPU podem ainda ser exibidas conforme as regras gerais, mas nenhum hook é injetado.
- **Atraso do agente:** novos processos são verificados a cada 80 ms. Processos de curta duração podem sair ou executar antes de a máscara ser aplicada; o agente não limita novas threads em um processo já existente (a configuração é de afinidade de processo). A reutilização de PID entre instantâneos é teoricamente possível (o agente pode confundir um novo processo com um PID conhecido e ignorá-lo; a janela prática é pequena).
- **Vários grupos de processadores:** a afinidade de CPU entre grupos usa conjuntos de CPU (afinidade suave, Windows 10 2004+); sistemas com um grupo (até 64 processadores lógicos) usam uma máscara rígida.
- **GPU:** a configuração se destina a aplicativos DirectX/DXGI e produz efeito após reiniciar o aplicativo; pode não funcionar para outras APIs ou processos em execução. `SpecificAdapter` requer Windows 11 22H2+; em sistemas mais antigos, somente Padrão, Economia de energia e Alto desempenho permanecem disponíveis.
- **Extensão de shell:** a guia é exibida somente para um `.exe` ou `.lnk` selecionado que aponta para um `.exe`. Para um atalho, o destino é resolvido quando Propriedades é aberto; se o destino estiver indisponível, a guia não é adicionada.
- Para atalhos, o modo de exibição da janela (`ShowCommand`) é lido, mas não é usado pelo inicializador.
- As configurações se aplicam ao caminho completo do `.exe`. Renomear ou mover um arquivo requer definir as opções novamente; os valores antigos do registro permanecem associados ao caminho antigo.
- A instalação e o registro são por usuário; outras contas devem instalar a extensão separadamente.

## Logs e depuração

- `DEVICE_AFFINITY_LOG=<file path>` habilita linhas de diagnóstico (UTF-8) no arquivo especificado. A tag da linha identifica o componente: `agent`, `launcher`, `hook` ou `page`. Defina a variável no ambiente do processo iniciado (agente, inicializador, visualização ou Explorer).
- `DEVICE_AFFINITY_NO_UI=1` — no Debug, o inicializador não exibe um `MessageBox` em erros (usado pelos testes); esta variável de teste não é compilada no Release.
- Opções do inicializador:
  - `--wait` — aguarda o aplicativo e retorna seu código de saída;
  - `--quiet` — suprime janelas de erro e saída stderr (o código de erro ainda é retornado);
  - `--help` — exibe a ajuda.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` abre a página em um processo separado. `--cpu-demo` é exclusivo do Debug e substitui a topologia de CPU sintética (um processador P+E, dois processadores CPU0/CPU1 ou muitos núcleos) para verificar agrupamento, rótulos `CPU<N>` e rolagem.

## Compilação, instalação e testes

Consulte **[BUILDING.md](BUILDING.md)** para pré-requisitos, compilações Release e Debug, parâmetros de instalação/desinstalação, registro e os comandos completos de teste.

## Estrutura do projeto

```text
CMakeLists.txt              x64/x86 build configuration and version 1.0.0
VERSION                     current version (1.0.0)
build.ps1                   build; tests and probe are Debug-only
install.ps1                 per-user installation/removal
scripts/integration-test.ps1 integration tests
scripts/build-standalone.ps1 build the standalone x86 SFX installer
scripts/standalone-*         embedded toggle and native-PowerShell launcher
dist/                       ready binaries (created by build.ps1)
artifacts/                  standalone SFX output (DeviceAffinitySetup.exe)
docs/screenshots/           property-page screenshots
src/
  common/                   errors, console, log, registry, strings, environment, types
  core/                     CPU topology, GPU/DXGI, GPU preferences, settings,
                            process affinity, capability gate
  hook/                     HookMain.cpp — NtCreateThreadEx hook DLL
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — launcher and shortcut parsing
  agent/                    AgentMain.cpp — background agent
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — standalone page-preview host
  probe/                    ProbeMain.cpp — test probe (Debug only)
tests/
  TestMain.cpp              core unit tests
  ShellSmokeTests.cpp       COM server and property-page smoke tests
third_party/minhook/        vendored MinHook (BSD-2-Clause)
third_party/7zip/           x86 7-Zip SFX host and public-domain notice
```

## Componentes de terceiros

- [MinHook](https://github.com/TsudaKageyu/minhook) — biblioteca de interceptação de funções, licença BSD-2-Clause (consulte `third_party/minhook/LICENSE.txt`). Usada somente nas DLLs de hook.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — host autoextraível x86 `7zSD.sfx` para o instalador independente opcional, colocado no domínio público por Igor Pavlov. O manifesto `asInvoker` e os scripts do DeviceAffinity são separados; consulte `third_party/7zip/`.

## Licença e atribuição

O DeviceAffinity é distribuído sob a **Licença MIT**; consulte [LICENSE](LICENSE).

O código do projeto foi gerado com **DeepSeek V4.1 Flash 1214** e **NemoChonk Nano 95B**. Consulte [NOTICE.md](NOTICE.md) para atribuição e avisos de terceiros.
