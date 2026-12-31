# Raspberry Pi Pico WH 가젯 (사이드 프로젝트)

Meta의 "뮤즈 참(Muse Charm)"처럼, 폰 없이도 독립 실행되는 AI 전용 하드웨어를
목표로 함. AiChat 앱 본체와 같은 포지셔닝: **무한 토큰(API 요금 없음) + 완전
오프라인 온디바이스 AI** — 클라우드 서버/계정/로그인 전부 없음.

## 두 가지 펌웨어 — 완전 오프라인 토이 모델 vs 진짜 Gemini 채팅

같은 화면(대화창+자판) UI를 공유하는 펌웨어 두 개를 따로 빌드함, 트레이드오프가
완전히 달라서 하나로 합치지 않음:

| | `firmware/llm/` (`aichat_llm_demo`) | `firmware/gemini/` (`aichat_gemini_chat`) |
|---|---|---|
| 모델 | stories260K (26만 파라미터, 보드에 내장) | Gemini API (구글 서버) |
| 네트워크 | 불필요 — 완전 오프라인 | WiFi 필수 |
| 계정/과금 | 없음 | 구글 API 키 필요, 호출당 과금 |
| 답변 품질 | 동화 이어쓰기 수준 (토이 모델) | 실제 대화형 AI 품질 |

"재미나이 같은 채팅 AI를 원한다"는 요청에서 시작됨 — 이 칩(RP2040, 264KB RAM,
FPU 없음)엔 물리적으로 그 정도 모델이 안 들어가서(최소 수십억 파라미터 필요,
우리 칩 예산의 ~1만 배), 오프라인 유지냐 Gemini API로 가냐를 사용자에게
직접 물어봤고 "둘 다"로 답해서 별도 펌웨어 두 개로 분리함.

## 보드: Pico WH + SEENGREAT Pico-1.3inch-LCD-Display (ESP32-S3-N16R8에서 변경)

처음엔 ESP32-S3-N16R8로 시작했다가, **Raspberry Pi Pico WH**로 바꿈.
- WH = Pico W(RP2040 + CYW43 WiFi/BT 칩)에 핀 헤더가 미리 납땜된 버전, 전기적으론
  Pico W와 동일 — WiFi 있음. 실물 사진으로 FCC ID(`2ABCB-PICOW`) 확인함, 진짜 W
  칩 맞음.
- 일반 Pico/Pico 2(W 없는 버전)는 무전 칩 자체가 없어서 폰과 WiFi로 통신하는
  이번 목표엔 안 맞음 — 그래서 W가 꼭 있어야 함.
- 보드가 바뀌면서 이전 ESP-IDF 펌웨어는 전부 버리고 **Pico SDK (C/C++, ARM
  GCC 툴체인)** 기반으로 새로 작성함.
- **실물 확인 (정정)**: 처음엔 겉모습으로 Waveshare Pico-LCD-1.3로 착각했지만,
  뒷면 실크스크린(`SEENGREAT` 로고)으로 확인한 결과 실제로는 **SEENGREAT
  Pico-1.3inch-LCD-Display** — 외형은 거의 동일한 클론이지만 **SPI/버튼 핀
  배선이 완전히 다름**. ST7789 240x240 LCD, 5방향 조이스틱 + 버튼 4개(K1-K4)
  구성. (이 혼동 때문에 "백라이트는 켜지는데 화면이 까맣다"는 버그를 겪음 —
  아래 "현재 상태" 참고.)

## 왜 Meta의 `muse-gadget-sdk`를 그대로 안 쓰는가

`muse-gadget-sdk/` 에 Meta의 오픈소스 ESP32 펌웨어를 레퍼런스용으로 클론해둠
(Apache-2.0). 애초에 ESP32 계열만 지원하고 RP2040/CYW43는 지원 안 하지만, 설사
지원했어도 네트워킹 계층이 Meta 계정 전용 Noise 암호화 프로토콜 + `api.muse.ai`
VM API에 묶여 있어서 그대로 쓰면 "우리 로컬 AI"가 아니라 "Meta 생태계 위의 또
다른 클라이언트"가 됨. UI/디스플레이/마이크 드라이버 설계는 필요해지면 참고
자료로만 씀.

## 아키텍처 (클라우드 서버 없음)

```
[Pico WH] --같은 WiFi LAN--> [AiChat 폰 앱의 로컬 HTTP 서버] --> 온디바이스 llama.cpp
```

계정도, 로그인도, 외부 서버도 없음 — 가젯과 폰이 전부인 사람의 집 WiFi 안에서만
동작. API 호출 과금이 없으니 "무한 토큰"이 문자 그대로 성립함 (추론 속도/배터리
한계는 있지만 사용량 과금은 없음).

## 현재 상태

- **WiFi 연결 검증 완료** — 재부팅 후 USB 시리얼 로그:
  ```
  AiChat Gadget booting on Raspberry Pi Pico W (RP2040 + CYW43)
  Connecting to SSID 'APPLE'...
  WiFi connected. IP: 192.168.0.63
  ```
  DHCP로 실제 IP 받아온 것까지 확인함.
- **LCD + 버튼 드라이버 검증 완료** — 처음엔 Waveshare 핀맵(SPI1: SCK=GP10,
  MOSI=GP11, CS=GP9, DC=GP8)으로 작성했다가, 백라이트는 켜지는데 화면 내용이
  하나도 안 나오는 버그를 겪음. 원인 진단 과정:
  1. 백라이트만 토글하는 진단 펌웨어 → 백라이트 자체는 정상 동작 확인.
  2. SPI 속도를 40MHz→1MHz로 낮추고 리셋 지연을 늘려도 변화 없음 (타이밍
     문제 아님).
  3. MicroPython + SEENGREAT **공식 미수정 데모**를 그대로 돌려도 동일하게
     까만 화면 → 내 코드 버그가 아니라 핀 배선 자체가 틀렸다는 뜻.
  4. 보드 뒷면 사진에서 `SEENGREAT` 로고 발견 → 공식 위키
     (seengreat.com/wiki/168/pico-1-3inch-lcd-display)에서 실제 핀맵 확인:
     SPI0: SCK=GP6, MOSI(SDA)=GP7, CS=GP5, DC=GP11, RST=GP12, BL=GP13.
     RST/BL만 우연히 같은 번호라서 백라이트만 멀쩡했던 것.
  5. 핀맵 수정 + 5방향 조이스틱(UP/DOWN/LEFT/RIGHT/CENTER) · K1-K4 버튼 전체
     반영 후 재빌드·재플래시 → **실제 하드웨어에서 RGBW 자가진단 색상 전환 +
     WiFi 상태바가 화면에 정상 표시됨을 확인.**
- **HTTP 클라이언트 검증 완료** — lwIP raw TCP API 기반으로 블로킹 스타일
  HTTP/1.1 클라이언트(`firmware/main/http_client.c`) 작성, 조이스틱 CENTER
  버튼으로 `POST /chat` 요청 트리거. 이 맥에 띄운 테스트용 가짜 서버로 4번
  연속 검증(매번 `status=200` 정상 응답 수신). AiChat 폰 앱의 실제 로컬 서버는
  아직 별도 작업 — `wifi_config.h`의 `SERVER_IP`/`PORT`/`TOKEN`만 바꾸면 바로
  연결될 구조.
- `firmware/`: Pico SDK (v2.1.1, `lib/cyw43-driver` + `lib/lwip` 서브모듈 포함).
- WiFi 자격증명/서버 설정은 `firmware/main/wifi_config.h` (gitignored,
  `.h.example`이 템플릿)에 로컬로만 저장 — 커밋 안 됨.

## 온디바이스 LLM — 진짜로 보드 혼자 AI 돌리기 (`firmware/llm/`)

HTTP 릴레이(위)는 "폰의 AI를 가젯에서 호출"하는 거고, 이건 그것과 별개로
**가젯 자체에서 언어모델을 돌리는** 것 — WiFi도 폰도 필요 없음. 별도 펌웨어
이미지(`aichat_llm_demo`)로 빌드됨, 메인 WiFi 가젯 펌웨어와는 독립적.

- **모델**: [karpathy/llama2.c](https://github.com/karpathy/llama2.c) (MIT)의
  추론 코어를 RP2040용으로 직접 포팅. 체크포인트는
  [karpathy/tinyllamas](https://huggingface.co/karpathy/tinyllamas)의
  `stories260K` (26만 파라미터, MIT) — dim=64, 5 layers, 8 heads, vocab=512.
  TinyStories 데이터셋으로 학습된 영어 짧은 동화 생성 모델.
- **왜 이 모델인가**: RP2040은 SRAM이 264KB뿐이고 하드웨어 FPU가 없음(연산은
  전부 소프트웨어 에뮬레이션) — 일반적인 수백MB~수GB급 LLM은 물리적으로 불가능.
  `kiliczsh/pico-ai` 프로젝트가 정확히 이 보드(Pico W)에서 이 모델을 41 tok/s로
  구동한 실측 사례를 공개해서, 실제로 가능하다는 걸 먼저 확인 후 시작함(단, 그
  프로젝트 자체엔 명시적 라이선스가 없어서 코드는 보지 않고 원본인 MIT
  `llama2.c`의 `run.c`에서 직접 새로 포팅함 — 아래 "주의" 참고).
- **포팅 내용** (`firmware/llm/llm.c`): `rmsnorm`/`softmax`/`matmul`/`forward`
  (RoPE, 멀티헤드 어텐션, SwiGLU FFN)를 `run.c`와 동일한 수식으로 재작성하되,
  가중치는 `mmap()` 대신 RP2040의 XIP 플래시 매핑 주소를 직접 포인터로 읽음
  (플래시 자체가 메모리 매핑돼 있어서 파일시스템/복사가 필요 없음). 토크나이저
  (BPE encode/decode)도 `tok512.bin`을 직접 파싱하는 공개 포맷 파서를 새로
  작성해 포팅.
- **RAM 예산**: 모델의 원래 학습 seq_len(512)대로 KV 캐시를 할당하면 640KB로
  264KB SRAM에 안 들어가서, `RUNTIME_MAX_SEQ_LEN=64`로 줄여서 할당(레이어 5개 ×
  64 스텝 × kv_dim 32 × 2(key+value) ≈ 80KB) — 전체 RAM 사용량 약 93KB
  (`bss` 실측치), 264KB 중 여유 있음. WiFi 가젯 펌웨어와 합치는 것도 이 여유
  덕분에 향후 가능해 보임(아직 안 해봄, 아래 "다음 단계" 참고).
- **플래시 레이아웃**: 펌웨어는 플래시 시작부터, 모델 가중치(원본 바이너리에서
  28바이트 Config 헤더만 제거한 순수 가중치, ~1MB)는 `0x100000`(1MiB 지점)
  오프셋에 별도로 플래시됨 — `scripts/model_to_uf2.py`가 UF2 포맷을 직접 구현해
  패킹(picotool 불필요, BOOTSEL 드라이브에 드래그만 하면 됨). 펌웨어 업데이트가
  모델 영역을 건드리지 않음.
- **주의 — 라이선스**: `kiliczsh/pico-ai`는 이 보드에서 이 모델을 돌린 것을
  처음 공개 증명한 프로젝트지만 리포에 명시적 라이선스 파일이 없어서, 그 코드는
  읽기만 하고 베끼지 않음 — 실제 구현은 전부 MIT `llama2.c`의 `run.c`에서
  새로 포팅했고, 토크나이저 바이너리 파서(`scripts/gen_tokenizer_header.py`)와
  UF2 패커(`scripts/model_to_uf2.py`)도 독자적으로 새로 작성함.
- **실제 하드웨어 검증 완료**: 모델 UF2 + 펌웨어 UF2 순서대로 플래시 →
  재부팅 → 시리얼 로그:
  ```
  mole had many crayons. He liked to play with his friends. One day, he
  found a ball in the meadow. The mouse had a
  --- done in 29499 ms ---
  ```
  약 60토큰에 29.5초 (~2 tok/s, fp32 소프트웨어 연산 기준 — 정수 양자화 등
  속도 최적화는 아직 안 함). 조이스틱 CENTER 버튼으로 재생성 가능, 화면 상태바
  흰색(생성 중)→초록(완료)도 확인됨.
- **LCD에 실제 글자 출력 검증 완료**: 처음엔 색깔 네모만 보였는데, 퍼블릭
  도메인 `font8x8_basic` 폰트(dhepper/font8x8, 원저작자 IBM VGA 폰트 공개 표기)
  로 `st7789_text.c`에 텍스트 렌더러 추가 — 토큰이 생성될 때마다 누적된 전체
  스토리를 다시 그려서 화면에 실시간으로 글자가 타이핑되듯 나타남. 실기에서
  "이야기가 써져"로 사용자 직접 확인함.
  - **한국어 출력은 안 됨 — 구현 미비가 아니라 모델 자체의 한계**: 지금 쓰는
    stories260K는 영어 전용 학습 모델(vocab에 한글 토큰 없음), 공개된 가장
    작은 한국어 생성 모델(`psymon/Tiny-Ko-Stories-35M`, 3,500만 파라미터)도
    이 보드 플래시(2MB)보다 135배 가까이 커서 못 올라감 — 더 작은 공개
    한국어 모델이 나오기 전까진 하드웨어 한계로 막혀 있음. (화면 자체는 한글
    포함 임의 UTF-8 비트맵 폰트를 넣으면 띄울 수 있음 — 모델 출력이 아니라
    UI 라벨 같은 고정 문자열이라면 가능.)

### 빌드 및 플래시 (`firmware/llm/`)

```bash
# 1) 모델 다운로드 + UF2 패킹 (바이너리라 레포엔 안 올림, 매번 새로 받음)
cd firmware/llm/scripts
./fetch_and_pack_model.sh /tmp   # -> /tmp/aichat_model.uf2

# 2) 펌웨어 빌드 (firmware/ 전체를 cmake로 빌드하면 aichat_gadget과 같이 빌드됨)
export PICO_SDK_PATH=~/pico/pico-sdk
export PATH="$HOME/pico/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$PATH"
cmake -S firmware -B firmware/build && cmake --build firmware/build -j4
# -> firmware/build/llm/aichat_llm_demo.uf2

# 3) 플래시: BOOTSEL로 RPI-RP2 드라이브 띄운 뒤, 모델 UF2 먼저 복사(재부팅 안
#    됨, 정상 -- 유효한 프로그램이 아니라 데이터라서), 그대로 BOOTSEL 상태
#    유지된 채로 펌웨어 UF2를 이어서 복사(이번엔 정상 재부팅됨).
cp /tmp/aichat_model.uf2 /Volumes/RPI-RP2/
cp firmware/build/llm/aichat_llm_demo.uf2 /Volumes/RPI-RP2/
```

- **채팅 UI로 전환, 화면 겹침 버그 발견+수정**: 처음엔 "프리셋 문장 선택" 메뉴
  방식이었다가, 사용자가 "채팅처럼 쓰고 싶다"고 해서 항상 떠 있는 자판 +
  대화창(You/AI) 구조로 바꿈. 바꾼 직후 두 번째 대화를 보내면 화면이 깨지는
  버그 발생 — 원인은 글자 수 기준 트림이 실제 줄바꿈(단어 경계 없이 글자 수로만
  wrap)을 반영 못 해서, 화면에 보이는 줄 수를 넘는 걸 못 걸러낸 것. 실제 보이는
  줄 수까지 시뮬레이션해서 트림하도록 고치고, 추가로 "최신 대화 1턴만 표시"로
  바꿔서 화면이 작아서 생기는 혼란 자체를 없앰.

## Gemini API 채팅 (`firmware/gemini/`) — 진짜 대화형 AI를 원할 때

같은 자판+대화창 UI를 그대로 쓰되, stories260K 대신 WiFi로 Gemini API를 호출함.
"재미나이 같은 채팅 AI 원해" 요청에서 시작 — 이 칩엔 그 정도 모델이 물리적으로
안 들어가므로, 오프라인 유지 vs API 전환을 물어봤고 "둘 다"로 답해서 별도
펌웨어로 분리함 (위 표 참고).

- **TLS 클라이언트**: lwIP의 `altcp_tls`(mbedtls 백엔드)로 직접 구현, 공식
  pico-examples의 `pico_w/wifi/tls_client/tls_common.c` (BSD-3-Clause) 연결
  처리 패턴을 따름. `mbedtls_config.h`/TLS 관련 `lwipopts.h` 설정도 같은 공식
  예제에서 그대로 가져옴 (수백 개의 `MBEDTLS_*` 매크로를 직접 고르는 건
  재발명할 이유가 없는 보일러플레이트라 공식 출처를 그대로 신뢰).
- **보안 트레이드오프 (의도적, 숨기지 않음)**: 인증서 검증을 안 함
  (`MBEDTLS_SSL_VERIFY_OPTIONAL`, CA 인증서 미탑재) — 신뢰하는 집 WiFi에서
  취미 프로젝트로 쓰기엔 괜찮지만, 같은 WiFi의 악의적인 기기가 API 키/응답을
  가로챌 수 있다는 뜻. 민감한 용도로는 CA 인증서 검증을 켜야 함.
- **실기 브링업 중 발견한 진짜 버그 — 초기화 순서가 보드를 완전히 멈춤**:
  `st7789_init()`/`buttons_init()`을 `cyw43_arch_init()`보다 먼저 부르면
  (`firmware/main/`, `firmware/llm/`에선 멀쩡히 되던 순서) 이 펌웨어에서는
  보드가 완전히 조용해짐 — 시리얼 출력 0바이트, USB 장치 자체가 아예 안 잡힘.
  이진 탐색으로 원인 좁힘: ① WiFi 연결 로직만 있는 최소 빌드 → 정상 동작
  ② 거기에 디스플레이 초기화를 "먼저" 추가 → 재현 ③ 순서를 뒤집어(WiFi 먼저)
  같은 디스플레이 코드 추가 → 정상 동작. 이 프로젝트만 쓰는 더 큰
  `lwipopts.h`(TLS용 `TCP_WND=32768`)와 mbedtls 링크 조합이 원인으로 추정 —
  `firmware/main/`, `firmware/llm/`은 이 제약이 없어서 디스플레이를 먼저 초기화
  해도 괜찮음. 최종 코드는 WiFi 연결 완료 후 디스플레이를 초기화하도록 재배치.
- **실제 하드웨어 검증 완료**: WiFi 연결 → 자판으로 "hello" 입력 → Gemini API가
  `gemini-2.0-flash`는 단종됐다며 `gemini-3.8-flash`를 쓰라는 에러를 반환 (모델명
  빼고는 TLS/DNS/JSON 파싱 전부 정상 동작했다는 뜻) → 모델명 수정 후 재시도 →
  실제 응답 수신: `"Hello! How can I help you today?"`.

### 빌드 및 플래시 (`firmware/gemini/`)

```bash
# wifi_config.h (firmware/main/, gitignored)에 GEMINI_API_KEY 추가 필요 --
# aistudio.google.com/apikey 에서 무료로 발급 (구글 계정만 있으면 됨)

export PICO_SDK_PATH=~/pico/pico-sdk
export PATH="$HOME/pico/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$PATH"
cmake -S firmware -B firmware/build && cmake --build firmware/build -j4 --target aichat_gemini_chat
# -> firmware/build/gemini/aichat_gemini_chat.uf2 (~950KB -- TLS/mbedtls makes it much bigger
#    than the other two firmwares; a plain `cp` to RPI-RP2 has silently truncated this file more
#    than once during testing -- `dd` or verifying the copy completed is safer for this one)
```

## 다음 단계

1. AiChat 폰 앱에 로컬 HTTP 서버(같은 WiFi 안에서만 응답, 외부 포트포워딩 없음)
   추가 — 채팅 요청을 받아 온디바이스 모델로 답변.
2. 가젯이 폰의 로컬 IP로 HTTP 요청 → 조이스틱/버튼으로 질문 선택/입력 → LCD에
   답변 표시 순서로 기능 확장 (마이크가 캐리어 보드에 없어서, 음성 입력은 버튼
   UI로 대체하거나 별도 마이크 모듈 추가 필요).
3. 온디바이스 LLM을 WiFi 가젯 펌웨어(`firmware/main/`)와 합치는 것 검토 — RAM
   여유는 있어 보이지만(위 참고) 실제로 같이 돌려본 적은 없음.
4. 속도 개선(아직 안 함): int8 양자화, 듀얼코어 분산, 핫 가중치 SRAM 캐싱 등 —
   `kiliczsh/pico-ai`가 공개한 측정치(41 tok/s)가 이런 최적화들로 도달한 수치라,
   얼마나 더 빨라질 수 있는지의 실증 상한선으로 참고함.

## 빌드하는 법

```bash
export PICO_SDK_PATH=~/pico/pico-sdk
export PATH="$HOME/pico/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$HOME/pico/cmake-3.31.6-macos-universal/CMake.app/Contents/bin:$PATH"
cp firmware/main/wifi_config.h.example firmware/main/wifi_config.h  # 실제 값으로 수정
cmake -S firmware -B firmware/build
cmake --build firmware/build -j4
# -> firmware/build/main/aichat_gadget.uf2
```
