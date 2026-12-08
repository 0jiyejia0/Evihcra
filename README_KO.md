<p align="center"><a href="README.md">简体中文</a> · <a href="README_JA.md">日本語</a> · <b>한국어</b> · <a href="README_EN.md">English</a> · <a href="README_FR.md">Français</a> · <a href="README_RU.md">Русский</a> · <a href="README_AR.md">العربية</a> · <a href="README_TR.md">Türkçe</a></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="Evihcra 아이콘" /></p>

<h1 align="center">不压缩包 · Evihcra</h1>

<p align="center"><b>파일을 더 크게 만들어도, 정상적으로 압축을 풀 수 있습니다.</b><br/>무의미한 채우기 데이터 없이 표준 압축 형식을 사용합니다. 모든 처리는 로컬에서 수행하며 네이티브 Windows UI와 CLI를 제공합니다.</p>

## 📥 다운로드

- [GitHub Releases · v0.1.3](https://github.com/Henglie/Evihcra/releases/tag/v0.1.3)
- Windows x64 / x86 / ARM64, Linux x64 CLI, macOS Universal, Android 테스트 패키지. 전체 패키지는 Evihcra 자체로 인코딩하며 앞의 다섯 패키지는 약 **10 MiB**입니다. 3 ABI Android APK 자체가 10 MiB를 초과하므로 Android 전체 패키지는 약 **24 MiB**입니다. `SHA256SUMS.txt`를 제공합니다. [macOS 빌드 상태](https://github.com/Henglie/Evihcra/actions/workflows/macos.yml).
- [바이두 넷디스크](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000) · 추출 코드: `0000`
- [Quark Drive](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-en.png" width="96%" alt="목표 비율 300%로 ZIP을 만드는 Evihcra 영문 UI" /></p>

## ✨ 주요 기능

- 파일이나 폴더를 **원본보다 큰 압축 파일**로 만듭니다. 일반 압축 해제 프로그램으로 원본을 복원할 수 있습니다.
- `300%` 같은 목표 비율이나 `10 MiB` 같은 목표 크기를 입력하고, 도달 가능한 결과를 미리 확인한 뒤 생성합니다.
- 최대화 옵션으로 현재 인코딩 템플릿의 ‘비효율’을 최대한 활용합니다. DEFLATE는 1바이트마다 블록 하나를 쓰고 각 블록에 RFC 1951이 허용하는 가장 넓은 동적 헤더를 붙여 원시 스트림 기준 약 **28950%**(GZIP 다중 Member 연결 시 약 **31000%**), XZ는 1바이트마다 SHA-256 검사 4-필터 독립 Stream을 써서 약 **11200%**, 7z LZMA2는 1바이트마다 LZMA 인코딩 청크 하나를 써서 약 **1200%**, Bloatli 레벨 11은 최대 **96250%**, BZip2는 6개 도미노 체인 테이블로 약 **522300%**에 이릅니다([압축률 상·하한 수학 증명(영어)](docs/BOUNDS_PROOF_EN.md)).
- 스트리밍 읽기·쓰기 및 암호화. 입력·출력 크기, 항목 수, 블록 수에 기본 상한이 없으며 큰 ZIP은 자동으로 ZIP64를 사용합니다.
- ZIP, 7z, gzip, zlib, XZ와 폴더용 TAR 조합 형식을 생성합니다.
- ZIP AES-256, ZipCrypto 또는 7z AES-256으로 내용을 보호합니다.
- CLI에서 크기 예측, 생성, JSON 출력, 엄격한 비율 오차 제한을 지원해 스크립트와 AI 도구에서 사용할 수 있습니다.
- docx / xlsx / pptx 내부 ZIP을 다시 인코딩합니다. 문서 구성 요소의 내용을 유지하며 원래 문서 형식으로 열 수 있습니다.
- UI와 CLI는 중국어·일본어·한국어·영어·프랑스어·러시아어·아랍어·튀르키예어를 지원합니다. 아랍어는 RTL 배치를 제공합니다.

인코딩 오버헤드 연구, 압축 테스트 데이터 제작, 허프먼 코딩 실험에 써도 좋고, 파일 몇 개를 넣고 얼마나 커지는지 구경해도 됩니다. 늘어난 디스크 공간은 정말로 차지합니다. 😂

## 🚀 사용 방법

1. **Evihcra.exe**를 엽니다.
2. 파일/폴더 추가 버튼을 누르거나 창으로 끌어다 놓습니다.
3. 오른쪽에서 형식, 목표(`%` 비율 또는 바이트 단위 크기), 암호화 방식을 선택합니다.
4. 아래에서 아직 존재하지 않는 출력 파일명을 지정합니다.
5. 크기 예측 버튼으로 원본 크기, 출력 크기, 실제 비율을 확인합니다.
6. 생성 버튼을 누릅니다. 완료 후 출력 폴더를 열어 일반 프로그램으로 압축을 풉니다.

원본은 수정하지 않으며 기존 출력 파일도 덮어쓰지 않습니다. 취소하면 현재 작업을 멈추고, 완성된 결과만 최종 위치에 저장합니다.

## 📐 300%는 얼마나 큰가요?

**비율 = 최종 압축 파일 바이트 수 ÷ 원본 파일의 총 바이트 수 × 100%**

`300%`는 약 3배 크기입니다. 잘못 적은 게 아닙니다. 숫자가 클수록 ‘역압축’이 강해집니다. 컨테이너 디렉터리, 체크섬, 암호화 등 필수 오버헤드도 최종 크기에 포함됩니다. 빈 폴더는 분모에 더하지 않으며 모든 원본이 비어 있으면 비율은 정의되지 않습니다.

동봉된 0.1.0 데모는 3개 파일, 총 **208,484바이트**에서 **625,491바이트** ZIP을 만들며 실제 비율은 **300.019%**입니다. 0.1.1은 코드표 조합과 파일 간 오차 배분을 개선하여 같은 입력으로 **625,452바이트, 정확히 300%**를 만듭니다. 두 결과 모두 동일한 원본으로 복원됩니다.

![데모 원본 3개와 demo-300.zip의 압축 속성](docs/images/demo-result.png)

화면의 압축 크기는 압축된 데이터 부분입니다. 여기서는 디렉터리 등 필수 오버헤드를 포함한 ZIP 전체 크기로 비율을 계산합니다.

코드 길이와 유효 데이터 블록 수는 이산적이므로 모든 목표를 정확히 달성할 수는 없습니다. UI는 실제 결과를 표시합니다. CLI `--tolerance`는 퍼센트포인트 단위입니다. `--tolerance 0.1`은 ±0.1퍼센트포인트 이내를 요구하며 충족할 수 없으면 파일 생성 전에 실패합니다.

## 📦 지원 형식

| 형식 | 입력 | 코덱 | 암호 보호 |
|---|---|---|---|
| ZIP | 여러 파일, 폴더, 빈 파일과 빈 폴더 | DEFLATE | AES-256 AE-2 / ZipCrypto |
| 7z | 여러 파일, 폴더, 빈 파일과 빈 폴더 | DEFLATE / LZMA2 | 7z AES-256 |
| gzip / zlib | 단일 파일 | DEFLATE | 없음 |
| XZ | 단일 파일 | LZMA2 | 없음 |
| br / tar.br | 단일 파일 / 여러 파일과 폴더 | Bloatli (표준 Brotli, 레벨 0–11) | 없음 |
| tar.gz / tar.zlib / tar.xz | 여러 파일과 폴더 | TAR + 해당 코덱 | 없음 |
| docx / xlsx / pptx | 해당 형식의 기존 Office 문서 1개 | 내부 ZIP 구성 요소 재인코딩, 외부 ZIP 추가 없음 | 없음 |

- 유니코드 파일명을 지원합니다. gzip / zlib / XZ에 폴더를 입력하려면 TAR 조합 형식을 선택하세요.
- ZIP 암호는 호환성을 위해 인쇄 가능한 ASCII만 허용합니다. **한글·중국어 등 유니코드 암호에는 7z AES-256**을 사용하세요.
- ZipCrypto는 보안이 약한 구형 방식입니다. 현재 7z는 파일 데이터만 암호화하므로 파일명은 보입니다. 빈 항목만 있는 7z는 데이터 암호화를 사용할 수 없습니다.
- RAR는 독립 오픈소스 연구 단계입니다. 현재 RAR 생성은 지원하지 않으며 외부 WinRAR도 호출하지 않습니다.
- Office 모드는 XML, 미디어, 관계 등 모든 구성 요소의 원본 바이트를 유지합니다. 비율의 분모는 입력 문서 파일 크기입니다. Word / Excel / PowerPoint 16.0에서 실제 열기 검증을 통과했으며 WPS는 미검증입니다. 디지털 서명 또는 ZIP 암호화가 적용된 문서는 현재 지원하지 않습니다.

## 🖼️ 화면 미리 보기

| 7z와 암호화(영문 UI) | 정보와 버전(영문 UI) |
|---|---|
| ![7z 인코딩 및 AES-256 설정](docs/images/encryption-en.png) | ![버전, 작성자, 저장소, 후원 버튼](docs/images/about-en.png) |

<details>
<summary>밝은 테마와 중국어 UI</summary>

![밝은 테마](docs/images/main-light.png)

![중국어 UI](docs/images/main-dark.png)

</details>

설정 메뉴에서 언어, 밝게/어둡게/시스템 테마, 강조색을 선택합니다. `Ctrl+A` 전체 선택, `Delete` 항목 제거, `Tab` / `Shift+Tab` 컨트롤 이동, `Esc` 진행 중 작업 취소.

## 🛠️ 실행과 빌드

Windows는 네이티브 C++ 프로그램입니다. 실행 시 Python, Qt, WebView, 7-Zip, 외부 암호화 DLL이 필요 없습니다. **GUI와 CLI는 정적으로 링크된 단일 `Evihcra.exe`에 통합**되어 있습니다. 더블 클릭하면 GUI, 명령을 전달하면 CLI가 실행됩니다.

소스 빌드에는 Visual Studio C++ 도구, Windows SDK, CMake, Ninja가 필요합니다.

```powershell
./tools/build.ps1 -Arch x64
```

출력: `build/windows-x64-release/Evihcra.exe`. 다른 Windows 아키텍처는 `-Arch x86`, `-Arch arm64`로 빌드합니다. Linux는 CLI를 지원합니다. 자세한 내용은 [개발 안내(중국어)](CONTRIBUTING.md)를 참조하세요.

macOS는 네이티브 AppKit `.app`이며 Intel / Apple Silicon 공용 Universal 패키지입니다. CLI 경로는 `Evihcra.app/Contents/MacOS/Evihcra`. Android는 Compose Material 3와 공통 C++ 코어를 사용하며 Android 7.0+, arm64-v8a / armeabi-v7a / x86_64를 지원합니다. 시스템 파일 선택기로 가져오고 저장하며, 입력은 앱 전용 캐시에 스트리밍 복사한 후 처리합니다. 입력 캐시와 출력 공간을 모두 확보해야 합니다. 현재 APK는 디버그 서명 테스트 빌드이며 실기기 및 정식 서명 검증은 남아 있습니다. HarmonyOS는 연기되었습니다.

## ⌨️ 명령줄

프로그램이 있는 폴더에서 실행합니다.

```powershell
# 예측만 수행
.\Evihcra.exe plan "documents" -o "documents.zip" --target 300 --json
# 압축 파일 생성
.\Evihcra.exe create "documents" -o "documents.zip" --target 300
# 허용 오차 ±0.1퍼센트포인트
.\Evihcra.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1
# 대화형 암호 입력으로 7z 암호화
.\Evihcra.exe create "documents" -o "documents.7z" --encryption aes256 --ask-password
# 현재 템플릿 내에서 최대화
.\Evihcra.exe create "data.bin" -o "maximum.zip" --maximize
# 직접 열 수 있는 DOCX로 재인코딩
.\Evihcra.exe create "original.docx" -o "larger.docx" --target 300
```

`formats`는 지원 범위를 출력합니다. `--lang zh|ja|ko|en|fr|ru|ar|tr`로 언어를 선택하며 한국어는 `--lang ko`입니다. `--json` 필드명은 번역하지 않습니다. 암호는 `--ask-password` 또는 `--password-stdin`으로 입력하며 평문 암호 명령줄 인수는 없습니다. 전체 옵션은 `--help`. 대화형 `cmd.exe`에서 GUI 서브시스템 실행 파일의 종료를 기다리려면 `start /wait "" Evihcra.exe ...`를 사용합니다. 스크립트와 파이프에서는 직접 호출할 수 있습니다.

종료 코드: `0` 성공, `2` 인수 또는 제약 조건 오류, `3` 실행 오류, `130` 취소.

## 🧪 대용량 파일과 동봉 실험 자료

입력과 출력은 블록 단위로 처리하며 파일 전체를 메모리에 올리지 않습니다. 초기 64 MiB / 256 MiB 제한은 제거되었습니다. 입력·출력 크기, 항목 수, 블록 수에 기본적인 인위적 상한은 없습니다. 필요하면 `--max-input-mib`, `--max-output-mib`, `--max-blocks`로 제한합니다. 기본값 `0`은 무제한입니다.

ZIP32의 크기, 오프셋, 항목 수 범위를 넘으면 자동으로 ZIP64를 사용합니다. 실제 디스크 공간, 파일시스템, 형식의 정수 범위에는 제한을 받습니다. 쓰기 실패 또는 취소 시 이번 작업의 임시 출력을 정리하고 기존 파일은 덮어쓰지 않습니다.

4 GiB 초과 입력으로 약 7.5 GiB ZIP64를 생성해 독립적으로 압축을 풀었고, 65,536개 항목의 ZIP64도 검증했습니다. 데이터 버퍼 크기는 고정이지만 파일명과 디렉터리 메타데이터는 항목 수에 따라 증가합니다.

기사의 원본 `notes.txt`, `sample.bin`, `table.csv`와 실제 생성한 [`demo-300.zip`](实验文件/demo-300.zip)은 [`实验文件/`](实验文件/)에 들어 있습니다. 풀어서 비교하거나 원본 세 개를 넣어 직접 실험할 수 있습니다.

## 📋 현재 한계

- 최대화는 현재 인코딩 템플릿과 명시적으로 지정한 작업 제한 내에서 수행하며 수학적 전역 최적을 주장하지 않습니다. 다중 파일 비율 계획도 전역적으로 가장 가까운 결과를 보장하지 않습니다.
- **33100%는 이전 수학 문서에 나온 원시 DEFLATE 스트림의 거친 상한이며, 일반적으로 달성할 수 있는 최대화 설정이 아닙니다.** 최대화의 각 DEFLATE 블록에는 1바이트만 담습니다. 리터럴/길이 코드 길이 286개와 거리 코드 길이 30개를 모두 7비트 코드 길이 코드로 기록하고, 블록 종료 기호와 리터럴을 각각 15비트로 써서 바이트당 2316비트, 원시 스트림 기준 점근 28950%가 됩니다. ‘블록마다 최소 1바이트를 담는다’는 제약에서는 이것이 RFC 1951 동적 블록의 상한입니다. 컨테이너 오버헤드는 별도이며, 작은 파일의 전체 압축 비율은 더 높을 수 있습니다. 파일 이름이 `one.bin`인 1바이트 입력으로 402바이트 ZIP(40200%)을 만들어 Python, Info-ZIP, 7-Zip에서 모두 해제했습니다. 목표 비율이 이전 템플릿의 도달 범위 안에 있으면 결과물은 0.1.1과 바이트 단위로 동일하며, 범위를 넘을 때만 가장 넓은 헤더, LZMA 인코딩 청크, 다중 Block XZ를 사용합니다. 다중 Block XZ는 SHA-256 검사를 사용하므로 CRC 검사만 지원하는 디코딩 라이브러리(예: Rust의 lzma-rs 0.3)로는 읽을 수 없습니다. 또한 XZ Index는 16 GiB를 넘을 수 없어 Block 수는 약 86억 개를 넘으면 더 늘어나지 않습니다. 0.1.1 극한 스트림은 1 / 7 / 97 / 65536바이트 분할 독립 디코딩을 통과했으며, 끝부분을 자르면 미완료로 감지합니다. 미들웨어는 소비하지 않은 입력을 반복 처리하고 스트림 종료·체크섬·실제 길이를 확인해야 합니다. 제보된 원본 압축 파일과 미들웨어 정보가 없어 해당 문제의 원인은 미확정입니다.
- 파일 바이트, 경로, 빈 디렉터리를 보존하지만 원래 타임스탬프와 ACL 등은 완전히 보존하지 않습니다.
- Windows x64 / x86는 실행 검증을 했고 GUI는 주로 x64에서 검증했습니다. Windows ARM64는 크로스 빌드만 했으며 대상 기기 미검증입니다. Android JNI·독립 디코딩·유니코드는 Android 13 x86_64 에뮬레이터에서 검증했고 ARM 실기기는 미검증입니다. macOS 원격 빌드·실행·패키지 결과는 Actions를 참조하세요. Linux 네이티브 GUI는 미구현입니다.

## 💖 개인정보와 후원

파일과 암호는 로컬에서 처리하며 업로드, 네트워크 연결, 원격 측정은 없습니다. 설정은 언어, 테마, 강조색만 저장하며 암호는 저장하지 않습니다.

이 조금 엉뚱한 실험이 마음에 들었다면 정보 창의 후원 버튼으로 작성자에게 간식을 선물할 수 있습니다. 전적으로 선택 사항이며 기능에 영향을 주지 않습니다. QR 이미지는 EXE에 내장되어 EXE만 복사해 오프라인으로 열어도 표시됩니다.

## 📝 변경 사항

### 0.1.3

- **추가**: 목표 바이트 크기 기반 계획·생성(`--target-size` / `--size-tolerance` 및 각 GUI 단위 선택, @bupt-lxc 기여). 아카이브 수정 시간 모드(`--mtime`: 원본 / 현재 / 사용자 지정 / 고정 `1980-01-01`).
- **개선**: Bloatli 레벨 11 최대 팽창 상한 향상(@maxinglo 기여). 다운스트림 `evihcra-bern` 감사 표기 및 패키징 시 Android APK 버전 일치 검사 추가.
- **수정**: Windows Office 확장자 중복, 7z 디렉터리 메타데이터, 구 Windows SDK `NOMINMAX` 빌드, CLI 인수 경계, Office 재인코딩 Huffman/CRC 검증 수정.

전체 기록은 [CHANGELOG.md](CHANGELOG.md)를 참고하세요.


## 🌈 커뮤니티

- [Linux.Do](https://linux.do) — 이 프로젝트는 LinuxDo 커뮤니티를 높이 평가합니다!
- 네이티브 macOS UI를 기여한 [@mitian233](https://github.com/mitian233)에게 감사드립니다. [@xinaovo](https://github.com/xinaovo)의 Linux GUI / AppImage 프로토타입은 [Issue #2](https://github.com/Henglie/Evihcra/issues/2)에서 별도로 진행 중입니다.
- 다운스트림 프로젝트 및 감사: Rust 선언형 네이티브 UI 프레임워크 [Bern](https://github.com/AimesSoft/Bern)을 기반으로 FFI를 통해 본 프로젝트의 C/C++17 코어를 재사용하며 macOS / Windows / Linux / Android / iOS 5개 플랫폼으로 이식한 서드파티 버전 [evihcra-bern](https://github.com/MCDFsteve/evihcra-bern)을 만든 [@MCDFsteve](https://github.com/MCDFsteve)에게 감사드립니다([Issue #15](https://github.com/Henglie/Evihcra/issues/15)).

## ⭐ Star 추이

[![Star History Chart](https://api.star-history.com/svg?repos=Henglie/Evihcra&type=Date)](https://www.star-history.com/#Henglie/Evihcra&Date)

## 📚 문서와 라이선스

- [소개 기사(중국어)](介绍文章.md) · [개발 안내(중국어)](CONTRIBUTING.md) · [압축률 상·하한 수학 증명(영어)](docs/BOUNDS_PROOF_EN.md)
- 공개 저장소: https://github.com/Henglie/Evihcra
- 작성자: 恒烈 / Henglie / EternalBlaze.
- [Apache License 2.0](LICENSE) 적용. 내장 구성 요소는 [NOTICE](NOTICE)를 참조하세요.
- Copyright © 2026 Henglie.
