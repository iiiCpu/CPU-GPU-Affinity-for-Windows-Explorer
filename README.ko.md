# Windows Explorer용 CPU 및 GPU 어피니티 확장

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**버전 1.0.0**

DeviceAffinity는 실행 파일과 바로 가기의 속성 창에 **디바이스 어피니티** 탭을 추가하는 사용자별 Windows 셸 확장(속성 시트 확장)입니다. 각 애플리케이션에 대해 다음을 설정할 수 있습니다:

- 애플리케이션이 실행될 수 있는 논리 CPU를 선택합니다(CPU 어피니티);
- 프로세스 스레드의 최대 개수를 설정합니다(스레드 제한);
- 렌더링에 사용할 기본 그래픽 프로세서(GPU)를 선택합니다.

이 확장기능은 `.exe` 파일과 바로 가기를 위한 선택적 **디바이스 어피니티로 실행** 바로 가기 메뉴 명령도 제공합니다. 백그라운드 에이전트는 저장된 CPU 어피니티를 새 프로세스에 자동으로 적용할 수 있습니다.

모든 기능은 관리자 권한 없이 **사용자별로** 작동합니다: 파일은 사용자 프로필에 설치되며 등록은 `HKEY_CURRENT_USER\Software\Classes` 아래에 기록됩니다.

## 스크린샷

![DeviceAffinity 속성 페이지](docs/screenshots/device-affinity-page-en.png)

## 기능 및 지원 여부

탭과 각 섹션은 OS와 하드웨어가 해당 기능을 지원하는 경우에만 표시됩니다:

| 기능 | 요구 사항 |
|---|---|
| CPU 어피니티 (`cpuAffinity`) | Windows 7 (6.1) 이상 **및** 논리 프로세서가 2개 이상 |
| 스레드 제한 (`threadLimit`) | CPU 어피니티 지원, x86/x64 프로세스 아키텍처(ARM/ARM64 제외), **및** 설치 옵션 `-ThreadLimit`(별칭 `-EnableThreadLimit`) 활성화 |
| GPU 기본 설정 (`gpuPreference`) | Windows 10 1803 (10.0.17134) 이상 **및** 하드웨어 GPU가 최소 2개 |
| 특정 GPU (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) 이상, 그리고 `SpecificGPUOptionApplicable` 옵션 사용 가능 |

- 사용할 수 있는 기능이 없으면 속성에는 아예 탭이 추가되지 않습니다.
- 사용할 수 없는 섹션은 숨겨지고 나머지 섹션은 위로 이동하며, 하단에는 사용 가능한 설정만 설명됩니다.
- 하드웨어 GPU는 DXGI(`CreateDXGIFactory1`/`EnumAdapters1`)를 통해 열거됩니다. Microsoft Basic Render Driver와 같은 소프트웨어 어댑터는 제외됩니다. 특정 GPU 선택 항목은 `VendorId&DeviceId&SubSysId`를 기준으로 중복이 제거됩니다.
- `SpecificGPUOptionApplicable`은 먼저 `HKLM\Software\Microsoft\DirectX\GraphicsSettings`에서 `REG_DWORD`로 읽고, 그다음 `HKCU\Software\Microsoft\DirectX\GraphicsSettings`에서 읽습니다. 두 값 중 어느 것도 없으면 22621 빌드 임계값을 적용한다는 조건 하에 해당 옵션이 허용된 것으로 간주합니다.
- 스레드 제한 섹션은 **기본적으로 비활성화**됩니다. `DeviceAffinityLaunch` 바로 가기 메뉴 동사는 설치 옵션이 활성화된 경우에만 `exefile` 및 `lnkfile`에 등록됩니다. 런처도 이 저장된 옵션을 따르므로, 비활성화된 동안에는 이전에 저장된 스레드 제한이 무시됩니다.

## 구성 요소

| 구성 요소 | 목적 |
|---|---|
| `DeviceAffinityShell.dll` | 디바이스 어피니티 탭을 제공하는 COM 셸 확장 서버(`IShellExtInit` + `IShellPropSheetExt`) |
| `DeviceAffinityLauncher.exe` | `.exe`/`.lnk` 대상용 x64 런처로, CPU 어피니티와 활성화된 경우 스레드 제한(훅 기반 제한 포함)을 적용 |
| `DeviceAffinityLauncher32.exe` | 32비트 런처; 스레드 제한이 있는 x86 대상에 대해 x64 런처가 이 실행 파일로 위임 |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | `ntdll!NtCreateThreadEx`(MinHook)의 인라인 훅을 사용하는 x64/x86 훅 DLL |
| `DeviceAffinityAgent.exe` | 저장된 CPU 어피니티를 새 프로세스에 적용하는 x64 백그라운드 에이전트 |
| `DeviceAffinityPagePreview.exe` | Explorer 없이 독립 실행되는 속성 페이지 미리 보기; `--cpu-demo`는 Debug에서만 사용 가능 |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | 통합 테스트용 헬퍼 유틸리티(Debug 전용) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | 핵심 단위 테스트 및 셸 스모크 테스트(Debug 전용) |

## 빠른 시작

빌드, 설치, 제거 및 테스트 지침은 **[BUILDING.md](BUILDING.md)**에 있습니다.
확인 대화 상자와 함께 사용자별 설치 또는 제거를 제공하는 단일 자체 포함 x86 설치 프로그램을 빌드하려면, 해당 문서에 설명된 대로 `scripts\build-standalone.ps1`을 사용하여 `artifacts\DeviceAffinitySetup.exe`를 빌드하십시오. 관리자 권한은 필요하지 않습니다.

설치 후 `.exe` 파일이나 그에 대한 바로 가기의 속성 창을 열고 **디바이스 어피니티**를 선택하십시오. 이 페이지는 표준 파일 속성 페이지 크기(96 DPI에서 356×447 px; 203×238 DLU)를 사용하므로 탭을 추가해도 속성 창 크기가 커지지 않습니다.

## 사용법

### 디바이스 어피니티 탭

1. **CPU 어피니티**
   - 각 물리적 프로세서 패키지는 그룹 확인란과 `CPU0`, `CPU1`, … 레이블이 있는 별도의 블록으로 표시됩니다. 단일 패키지 컴퓨터에서는 모든 논리 프로세서가 `CPU0`에 속합니다.
   - 논리 프로세서는 텍스트 레이블이 없는 확인란 타일로 표시됩니다. `CPU<N>`, `P<N>`/`E<N>`, `T<M>` 식별자와 실제 Windows 논리 프로세서 번호는 도구 설명에서 확인할 수 있습니다.
   - 코어는 효율 등급별로 그룹화됩니다: 성능(P) 코어는 어두운 빨간색 테두리를, 효율(E) 코어는 어두운 초록색 테두리를 사용합니다. 하이브리드 코어가 없으면 P 그룹만 표시됩니다.
   - 코어의 SMT 스레드는 세로로 나란히 쌍으로 표시됩니다. SMT가 있는 P 코어의 그룹 확인란은 모든 스레드, 홀수 스레드, 짝수 스레드, 없음 순으로 전환됩니다. 다른 그룹의 경우 그룹을 선택하거나 선택 해제하기만 합니다.
   - 개별 스레드 확인란과 프로세서/그룹 확인란은 키보드 탐색(방향 키 및 Space)을 지원합니다.
   - 레이아웃은 사용 가능한 너비에 맞춰 대칭적인 행을 우선하여 조정됩니다. 내용이 세로로 들어가지 않으면 세로 스크롤 막대와 마우스 휠을 사용할 수 있습니다.
   - 모든 프로세서를 선택하면 어피니티 제한이 없음을 의미합니다. 페이지를 적용할 때 모든 프로세서의 선택을 해제하면 거부되며, 최소 하나의 프로세서를 선택해야 합니다.
2. **프로세스 스레드 제한** (설치 시 활성화된 경우에만)
   - 1~4096 사이의 값을 입력하십시오. 입력란을 비우거나 `0`을 입력하면 제한이 없습니다.
   - 잘못된 값과 4096을 초과하는 값은 오류 메시지와 함께 거부됩니다.
   - 이 제한은 선택적 바로 가기 메뉴 명령을 포함하여 `DeviceAffinityLauncher.exe`를 통해 프로세스를 실행할 때만 적용됩니다.
3. **기본 그래픽 프로세서**
   - 선택 항목에는 **기본(Windows가 결정)**, **전력 절약**, **고성능** 및 지원되는 시스템의 특정 어댑터 이름이 포함됩니다.
   - 저장된 특정 어댑터가 더 이상 없으면 **기본**이 선택됩니다.

하단에는 설정이 적용되는 시점이 설명됩니다. 에이전트가 실행 중인 동안에는 새 프로세스에 CPU 어피니티가 자동 적용되며, 스레드 제한은 런처/바로 가기 메뉴를 통해서만 적용됩니다. 에이전트가 없는 경우에는 런처를 통해 실행하여 설정을 적용해야 합니다. DirectX 애플리케이션의 경우 Windows가 애플리케이션을 재시작한 후 GPU 기본 설정을 적용합니다.

설정은 표준 `PSN_APPLY` 메커니즘을 통해 **확인**/**적용**으로 저장됩니다.

### 바로 가기 메뉴 및 런처

`-ThreadLimit` 옵션으로 설치하면 **디바이스 어피니티로 실행** 명령은 다음을 실행합니다:

```text
DeviceAffinityLauncher.exe "<target>"
```

런처는 다음과 같은 작업을 수행합니다:

- `.lnk` 대상, 인수, 작업 디렉터리, 표시 명령을 `IShellLinkW`/`IPersistFile`을 통해 확인합니다;
- 대상 실행 파일의 전체 경로에 대한 저장된 설정을 읽습니다;
- 대상 경로 뒤의 추가 명령줄 인수를 애플리케이션에 전달합니다;
- 일시 중단된 프로세스에 CPU 어피니티를 즉시 적용합니다;
- 저장된 설치 옵션이 활성화된 경우에만 스레드 제한을 적용합니다.

## 언어

UI는 번역 카탈로그를 사용하며 코드의 원본 문자열은 러시아어로 유지됩니다. 지원되는 언어는 **영어, 러시아어, 우크라이나어, 독일어, 프랑스어, 스페인어, 이탈리아어, 포르투갈어, 폴란드어, 네덜란드어, 중국어(간체), 일본어, 한국어** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`)입니다. 영어가 대체 언어로 사용됩니다.

언어 선택 순서:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE` 등; 짧은 코드와 Windows/BCP-47 문화 이름 허용);
2. Windows UI 언어(`GetUserDefaultUILanguage`);
3. 언어가 지원되지 않거나 번역이 없으면 영어 사용.

탭 제목, 페이지 컨트롤, 표준 속성 시트 버튼, CPU 도구 설명, 하단 설명, 검증 메시지, 미리 보기 도움말 및 바로 가기 메뉴 제목에는 각 언어의 번역이 제공됩니다. 동적 경로, 파일 이름, GPU 이름 및 프로세서 이름은 유지됩니다. 기술적인 런처, 레지스트리 및 DLL 주입 메시지는 전체 영어 카탈로그를 대체 언어로 사용합니다. 진단 로그는 원래 기술 메시지를 유지하므로 훅 DLL이 대상 프로세스 내부에서 `user32`에 의존하지 않습니다.

설치 프로그램은 동일한 Win32 LANGID 및 `DEVICE_AFFINITY_LANG` 재정의를 사용하므로 선택한 언어로 바로 가기 메뉴 제목을 등록합니다. 등록된 제목을 업데이트하려면 Windows 언어나 재정의를 변경한 후 설치 프로그램을 다시 실행하십시오. `build.ps1`은 보조 메시지를 영어로 출력합니다.

## 레지스트리 형식

### 애플리케이션 설정: `HKCU\Software\DeviceAffinity\Applications`

- 값 이름: 경로 정규화를 통해 반환된 `.exe` 파일의 전체 경로.
- 유형: `REG_SZ`.
- 형식: 끝에 세미콜론이 있는 `key=value;` 토큰의 시퀀스:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| 토큰 | 의미 |
|---|---|
| `v` | 형식 버전; `1`만 지원됩니다. 다른 값은 항목을 무효화합니다. |
| `affinity` | 각 프로세서 그룹에 대한 `group:mask` 형태의 CPU 어피니티입니다. 그룹은 10진수이고 mask는 최대 16개의 16진수 자릿수(64비트)입니다. 여러 그룹은 `;`로 구분되며(파싱 시 `,`도 허용됨), 예를 들어 `0:00000000000000FF;1:0000000000000003`입니다. |
| `threads` | 스레드 제한으로 1에서 4096 사이의 정수입니다. `0`이거나 토큰이 없으면 제한이 없습니다. |

규칙:

- 값이 없거나 `affinity`와 `threads` 토큰이 둘 다 없으면 기본 설정입니다.
- 기본 설정(모든 프로세서 선택, 제한 없음)을 저장하면 값이 삭제됩니다.
- 존재하지 않는 논리 프로세서의 비트는 무시됩니다. 모든 그룹에서 모든 프로세서를 선택하면 어피니티 제한이 없는 것으로 처리됩니다.
- `threads=0`은 제한 없음으로 처리됩니다.
- 잘못된 형식의 값이거나 알 수 없는 `v` 버전이면 기본 설정으로 처리되며, 페이지와 런처는 계속 작동합니다.
- 알 수 없는 토큰은 무시됩니다.

### 설치 옵션: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1`은 스레드 제한 섹션과 바로 가기 메뉴 동사를 활성화하고, 값이 없거나 `0`이면 비활성화합니다.
- `-ThreadLimit` 없이 설치하면 `0`을 기록하고 이전 설치에서 남은 바로 가기 메뉴 동사를 제거합니다.
- 제거하면 이 설치 옵션만 삭제되며 애플리케이션 설정과 GPU 기본 설정은 유지됩니다.

### GPU 기본 설정: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

이는 공식적인 사용자별 Windows 그래픽 설정 레지스트리 키입니다. 값 이름은 `.exe` 파일의 전체 경로이고 유형은 `REG_SZ`입니다. 확장기능은 `GpuPreference` 및 `SpecificAdapter` 토큰만 변경하고 다른 토큰(`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...` 등)은 원래 순서대로 유지합니다.

| UI 선택 항목 | 기록되는 값 |
|---|---|
| 기본(Windows가 결정) | `GpuPreference` 및 `SpecificAdapter`를 제거하고, 다른 토큰이 남아 있지 않으면 값 전체를 제거합니다 |
| 전력 절약 | `GpuPreference=1;` |
| 고성능 | `GpuPreference=2;` |
| 특정 GPU | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

특정 어댑터 ID는 `DXGI_ADAPTER_DESC1`에서 `VendorId:04X&DeviceId:04X&SubSysId:08X` 형식으로 구성되며(예: `1002&164E&00000000`), 대문자로 사용됩니다. `GpuPreference=1073741824`(`0x40000000`)는 Windows 11 22H2 이상에서 사용하는 특정 어댑터 선택을 표시합니다. 읽을 때는 `GpuPreference=0;`(기본)도 지원됩니다.

## 설정 적용 방법

### CPU 어피니티

**백그라운드 에이전트**(`DeviceAffinityAgent.exe`):

- 사용자 로그온 시 `HKCU\...\Run`을 통해(또는 수동으로) 시작합니다;
- `Local\DeviceAffinityAgent` 뮤텍스를 사용하여 단일 인스턴스만 허용하며, CPU 어피니티를 사용할 수 없으면 즉시 종료합니다;
- 시작 시 기존 PID를 기록하고 **이미 실행 중인 프로세스는 절대 수정하지 않습니다**;
- 80 ms마다 프로세스를 폴링하고(Toolhelp), 새 PID에 대해 `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`로 열어 전체 이미지 경로를 읽은 후 저장된 어피니티가 있으면 적용합니다;
- 선택이 하나의 프로세서 그룹에 속하고 프로세스 그룹과 일치하면 `SetProcessAffinityMask`를 사용하고, 그렇지 않으면 CPU 세트(`SetProcessDefaultCpuSets`는 프로세스용, `SetThreadSelectedCpuSets`는 기존 스레드용)를 사용합니다. 새 스레드는 프로세스 세트를 상속합니다. CPU 세트에는 Windows 10 2004 이상이 필요합니다;
- 접근할 수 없는 프로세스(시스템, 보호됨, 권한 상승됨)는 조용히 건너뜁니다. 로깅이 활성화된 경우 오류는 로그에 기록됩니다.

**런처**(`DeviceAffinityLauncher.exe`):

- 해당 코드가 실행되기 전에 일시 중단된 프로세스에 CPU 어피니티를 즉시 적용하고(CPU 세트 사용 시 주 스레드에도 적용)합니다. 따라서 첫 순간부터 제한이 적용되며 에이전트가 필요하지 않습니다;
- 어피니티에 대해 위임 없이 32비트 애플리케이션을 지원합니다.

### 스레드 제한

스레드 제한은 런처를 통해 프로세스를 실행하고 저장된 설치 옵션이 활성화된 경우에만 적용됩니다.

1. 런처는 대상 설정을 읽습니다. `threadLimit`을 사용할 수 있고 제한이 설정된 경우 다음과 같이 처리합니다:
   - 대상 PE 아키텍처를 확인합니다;
   - x64에서 x86 대상을 동일한 인수와 함께 `DeviceAffinityLauncher32.exe`로 위임합니다(32비트 런처와 `DeviceAffinityHook32.dll`이 그 옆에 있어야 합니다);
   - x64 대상(또는 x86을 대상으로 하는 32비트 런처)의 경우 자체 옆에 해당하는 `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll`이 있는지 확인합니다.
2. 대상은 자체 정렬된 환경 블록과 `DEVICE_AFFINITY_THREAD_LIMIT=<N>`을 포함하여 일시 중단 상태로 생성됩니다(`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`).
3. 구성된 경우 일시 중단된 프로세스에 CPU 어피니티를 적용합니다.
4. 런처는 매 실행마다 고유한 준비 이벤트 `Local\DeviceAffinityHookReady_<GUID>`를 만들고, 해당 이름은 `DEVICE_AFFINITY_HOOK_READY_EVENT`를 통해 대상 프로세스에 전달하며 이미存在する 이벤트는 거부합니다. 이후 `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`를 사용하여 `LoadLibraryW("<hook DLL path>")` 호출을 주입합니다. 성공하려면 스레드 반환 코드가 0이 아니고 준비 이벤트가 모두 필요합니다.
5. 훅 DLL은 `DllMain(PROCESS_ATTACH)`에서 `DEVICE_AFFINITY_THREAD_LIMIT`을 읽고 제한을 확인한 후 `ntdll!NtCreateThreadEx`의 MinHook 훅을 설치하고, 훅이 성공적으로 활성화된 후에만 준비를 신호합니다.
6. 주입, DLL 로드 또는 훅 설치가 실패하면 런처는 일시 중단된 프로세스를 종료하고 오류를 보고합니다 — 요청된 제한 없이 애플리케이션이 실행되지 않습니다. DLL 내부에서 훅이 실패하면 준비가 신호되지 않고 런처는 1.5초 후에 시간 초과됩니다.
7. 훅 설치가 성공한 후 주 스레드를 재개합니다.

`NtCreateThreadEx` 훅은 다음과 같이 동작합니다:

- 원자적 카운터(`InterlockedCompareExchange`)를 유지하며 주 스레드의 초기 값은 1입니다;
- 원래 함수를 호출하기 전에 슬롯을 예약하고, `counter >= limit`이면 `STATUS_TOO_MANY_THREADS`(`0xC0000129`; `CreateThread`는 오류 565 보고)를 반환합니다;
- 원래 호출이 실패하면 예약을 해제합니다;
- 각 새 스레드의 시작 함수를 감싸고 `__finally`에서 카운터 예약을 해제합니다. 정상 반환과 SEH unwinding 모두 처리합니다;
- `DisableThreadLibraryCalls`를 호출하며, 이제 스레드 종료 알림이 필요하지 않기 때문입니다.

UI, 설정 파서, 런처 및 훅 DLL에서 동일한 최대값 `4096`을 사용합니다.

### GPU 기본 설정

확장기능은 `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`에 쓰거나 삭제만 합니다. Windows는 다음 애플리케이션 실행 시에만 DirectX/DXGI를 사용하는 애플리케이션에 대해(Windows 그래픽 설정) 기본 설정을 적용할 시점을 결정합니다. OpenGL/Vulkan 등 다른 API에는 영향을 주지 않을 수 있으며 이미 실행 중인 프로세스에 즉시 적용되지 않습니다.

## 제한 사항 및 알려진 동작

- **스레드 제한**은 선택적 바로 가기 메뉴 또는 직접 명령줄을 통해 `DeviceAffinityLauncher.exe`로 실행된 프로세스에만 적용됩니다. 백그라운드 에이전트는 스레드 제한을 적용하지 않습니다.
- 대상 프로세스 내부의 `NtCreateThreadEx`만 훅킹됩니다. 다음은 계산하지 않습니다:
  - 훅 DLL이 로드되기 전에 생성된 스레드(예: 이전에 로드된 헬퍼 DLL이 생성한 스레드);
  - 다른 프로세스가 원격으로 생성한 스레드(예: 외부 `CreateRemoteThread`) 또는 다른 메커니즘으로 생성한 스레드(커널이 생성하는 일부 시스템 및 풀 스레드);
  - `ntdll!NtCreateThreadEx`를 우회하여 생성된 스레드(예: 직접 시스템 호출).
- 훅 설치 전에 프로세스가 일시 중단되면 주 스레드가 실행되지 않으므로 애플리케이션은 새 스레드를 생성할 수 없습니다.
- **보호 및 치트 방지 애플리케이션**, 런처가 상승되지 않은 상태에서 관리자로 시작된 프로세스, `CreateRemoteThread` 또는 서드파티 DLL을 차단하는 애플리케이션에는 스레드 제한을 적용할 수 없습니다. 런처는 오류를 보고하고 애플리케이션을 시작하지 않습니다. 에이전트는 접근할 수 없는 프로세스에 어피니티를 적용할 수 없습니다.
- **ARM64/ARM:** 스레드 제한은 지원되지 않으며 숨겨집니다(훅 DLL은 x86/x64용으로만 빌드됨). CPU 어피니티 및 GPU 설정은 일반적인 규칙에 따라 계속 표시될 수 있지만 훅은 주입되지 않습니다.
- **에이전트 지연:** 새 프로세스를 80 ms마다 폴링합니다. 단명 프로세스는 마스크가 적용되기 전에 종료되거나 실행될 수 있습니다. 에이전트는 이미 존재하는 프로세스의 새 스레드를 제한하지 않습니다(설정은 프로세스 어피니티). 스냅샷 사이의 PID 재사용이 이론적으로 가능하며(에이전트가 새 프로세스를 알려진 PID로 착각하여 건너뛸 수 있음), 실제 가능 구간은 작습니다.
- **여러 프로세서 그룹:** 그룹 간 CPU 어피니티는 CPU 세트(소프트 어피니티, Windows 10 2004+)를 사용하며, 그룹이 하나인 시스템(최대 64개의 논리 프로세서)은 하드 마스크를 사용합니다.
- **GPU:** 이 설정은 DirectX/DXGI 애플리케이션을 대상으로 하며 애플리케이션을 재시작한 후 적용됩니다. 다른 API나 실행 중인 프로세스에서는 작동하지 않을 수 있습니다. `SpecificAdapter`는 Windows 11 22H2 이상이 필요하며, 이전 시스템에서는 기본, 전력 절약, 고성능만 사용할 수 있습니다.
- **셸 확장기능:** 탭은 선택된 `.exe` 하나 또는 `.exe`를 대상으로 하는 `.lnk` 하나에만 표시됩니다. 바로 가기의 경우 속성 창이 열릴 때 대상을 확인하며, 대상을 사용할 수 없으면 탭을 추가하지 않습니다.
- 바로 가기의 경우 창 표시 모드(`ShowCommand`)를 읽지만 런처에서 사용하지 않습니다.
- 설정은 `.exe`의 전체 경로에 적용됩니다. 파일을 이름 변경하거나 이동하면 옵션을 다시 설정해야 하며, 이전 레지스트리 값은 이전 경로와 연결된 상태로 남습니다.
- 설치 및 등록은 사용자별이므로 다른 계정은 해당 확장기능을 별도로 설치해야 합니다.

## 로깅 및 디버깅

- `DEVICE_AFFINITY_LOG=<file path>`는 지정된 파일에 진단 줄(UTF-8)을 활성화합니다. 줄 태그는 `agent`, `launcher`, `hook` 또는 `page` 구성 요소를 식별합니다. 변수는 실행된 프로세스(에이전트, 런처, 미리 보기 또는 Explorer)의 환경에 설정하십시오.
- `DEVICE_AFFINITY_NO_UI=1` — Debug에서 런처는 오류 시 `MessageBox`를 표시하지 않습니다(테스트에서 사용). 이 테스트 변수는 Release에 컴파일되지 않습니다.
- 런처 스위치:
  - `--wait` — 애플리케이션을 대기하고 종료 코드를 반환;
  - `--quiet` — 오류 창과 stderr 출력을 억제(오류 코드는 반환됨);
  - `--help` — 도움말 표시.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]`는 페이지를 별도 프로세스에서 엽니다. `--cpu-demo`는 Debug 전용이며 그룹화, `CPU<N>` 레이블 및 스크롤을 확인하기 위해 합성 CPU 토폴로지(하나의 P+E 프로세서, 두 개의 CPU0/CPU1 프로세서 또는 여러 코어)를 대체합니다.

## 빌드, 설치 및 테스트

**[BUILDING.md](BUILDING.md)**에서 사전 요구 사항, Release 및 Debug 빌드, 설치/제거 매개변수, 레지스트리 등록 및 전체 테스트 명령을 확인하십시오.

## 프로젝트 구조

```text
CMakeLists.txt              x64/x86 빌드 구성 및 버전 1.0.0
VERSION                     현재 버전(1.0.0)
build.ps1                   빌드; 테스트와 프로브는 Debug 전용
install.ps1                 사용자별 설치/제거
scripts/integration-test.ps1 통합 테스트
scripts/build-standalone.ps1 독립 실행형 x86 SFX 설치 프로그램 빌드
scripts/standalone-*         내장 토글 및 기본 PowerShell 런처
dist/                       build.ps1이 생성하는 완성된 바이너리
artifacts/                  독립 실행형 SFX 출력(DeviceAffinitySetup.exe)
docs/screenshots/           속성 페이지 스크린샷
src/
  common/                   오류, 콘솔, 로그, 레지스트리, 문자열, 환경, 유형
  core/                     CPU 토폴로지, GPU/DXGI, GPU 기본 설정, 설정,
                            프로세스 어피니티, 기능 게이트
  hook/                     HookMain.cpp — NtCreateThreadEx 훅 DLL
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — 런처 및 바로 가기 파싱
  agent/                    AgentMain.cpp — 백그라운드 에이전트
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — 독립 실행형 페이지 미리 보기 호스트
  probe/                    ProbeMain.cpp — 테스트 프로브(Debug 전용)
tests/
  TestMain.cpp              핵심 단위 테스트
  ShellSmokeTests.cpp       COM 서버 및 속성 페이지 스모크 테스트
third_party/minhook/        번들된 MinHook(BSD-2-Clause)
third_party/7zip/           퍼블릭 도메인 공지와 함께 제공하는 x86 7-Zip SFX 호스트
```

## 서드파티 구성 요소

- [MinHook](https://github.com/TsudaKageyu/minhook) — 함수 훅킹 라이브러리로, BSD-2-Clause 라이선스입니다(`third_party/minhook/LICENSE.txt` 참조). 훅 DLL에만 사용됩니다.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — 선택적 독립 실행형 설치 프로그램을 위한 x86 `7zSD.sfx` 자체 압축 해제 호스트로, Igor Pavlov가 퍼블릭 도메인으로 공개했습니다. DeviceAffinity `asInvoker` 매니페스트와 스크립트는 별도입니다. `third_party/7zip/`를 참조하십시오.

## 라이선스 및 저작자 표기

DeviceAffinity는 **MIT 라이선스**에 따라 배포됩니다. [LICENSE](LICENSE)를 참조하십시오.

프로젝트 코드는 **DeepSeek V4.1 Flash 1214** 및 **NemoChonk Nano 95B**로 생성되었습니다. 저작자 표기와 서드파티 공지는 [NOTICE.md](NOTICE.md)를 참조하십시오.
