# Raspberry Pi Pico WH 가젯 (사이드 프로젝트)

Meta의 "뮤즈 참(Muse Charm)"처럼, 폰 없이도 독립 실행되는 AI 전용 하드웨어를
목표로 함. 클라우드 서버/계정 없이 **철저히 로컬**로만 동작 (AiChat 앱 본체와
같은 방향).

## 보드: Pico WH + Waveshare Pico-LCD-1.3 (ESP32-S3-N16R8에서 변경)

처음엔 ESP32-S3-N16R8로 시작했다가, **Raspberry Pi Pico WH**로 바꿈.
- WH = Pico W(RP2040 + CYW43 WiFi/BT 칩)에 핀 헤더가 미리 납땜된 버전, 전기적으론
  Pico W와 동일 — WiFi 있음. 실물 사진으로 FCC ID(`2ABCB-PICOW`) 확인함, 진짜 W
  칩 맞음.
- 일반 Pico/Pico 2(W 없는 버전)는 무전 칩 자체가 없어서 폰과 WiFi로 통신하는
  이번 목표엔 안 맞음 — 그래서 W가 꼭 있어야 함.
- 보드가 바뀌면서 이전 ESP-IDF 펌웨어는 전부 버리고 **Pico SDK (C/C++, ARM
  GCC 툴체인)** 기반으로 새로 작성함.
- **실물 확인**: 맨 Pico WH가 아니라 **Waveshare Pico-LCD-1.3** 캐리어 보드에
  장착돼 있음 — 1.3인치 LCD, 버튼 4개, RGB LED(WS2812 계열) 내장. Muse Charm
  처럼 화면+버튼으로 된 UI를 만들 실물 하드웨어가 이미 있다는 뜻 — 다음 단계에
  바로 활용 가능.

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
동작.

## 현재 상태

- **실제 보드에서 WiFi 연결 검증 완료** — BOOTSEL로 `aichat_gadget.uf2` 플래시 →
  재부팅 → USB 시리얼 로그:
  ```
  AiChat Gadget booting on Raspberry Pi Pico W (RP2040 + CYW43)
  Connecting to SSID 'APPLE'...
  WiFi connected. IP: 192.168.0.63
  ```
  DHCP로 실제 IP 받아온 것까지 확인함 (1단계 목표 완전히 달성).
- `firmware/`: Pico SDK (v2.1.1, `lib/cyw43-driver` + `lib/lwip` 서브모듈 포함).
  아직 HTTP 호출 없음 — 폰 앱 쪽 로컬 서버가 아직 없어서.
- WiFi 자격증명은 `firmware/main/wifi_config.h` (gitignored, `.h.example`이
  템플릿)에 로컬로만 저장 — 커밋 안 됨.

## 다음 단계

1. **Waveshare Pico-LCD-1.3 드라이버 추가** — SPI로 1.3" LCD 초기화, 버튼 4개
   GPIO 읽기, RGB LED 제어. 디스플레이 datasheet/예제 코드가 필요하면
   `muse-gadget-sdk`의 avatar-rendering 설계를 참고용으로 볼 수 있음 (단, 거긴
   ESP32 전용 드라이버라 포팅은 필요).
2. AiChat 폰 앱에 로컬 HTTP 서버(같은 WiFi 안에서만 응답, 외부 포트포워딩 없음)
   추가 — 채팅 요청을 받아 온디바이스 모델로 답변.
3. 가젯이 폰의 로컬 IP로 HTTP 요청 → 버튼으로 질문 선택/입력 → LCD에 답변 표시
   순서로 기능 확장 (마이크가 캐리어 보드에 없어서, 음성 입력은 버튼 UI로 대체
   하거나 별도 마이크 모듈 추가 필요).

## 빌드하는 법

```bash
export PICO_SDK_PATH=~/pico/pico-sdk
export PATH="$HOME/pico/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$HOME/pico/cmake-3.31.6-macos-universal/CMake.app/Contents/bin:$PATH"
cp firmware/main/wifi_config.h.example firmware/main/wifi_config.h  # 실제 값으로 수정
cmake -S firmware -B firmware/build
cmake --build firmware/build -j4
# -> firmware/build/main/aichat_gadget.uf2
```
