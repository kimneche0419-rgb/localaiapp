# Raspberry Pi Pico WH 가젯 (사이드 프로젝트)

Meta의 "뮤즈 참(Muse Charm)"처럼, 폰 없이도 독립 실행되는 AI 전용 하드웨어를
목표로 함. 클라우드 서버/계정 없이 **철저히 로컬**로만 동작 (AiChat 앱 본체와
같은 방향).

## 보드: Pico WH (ESP32-S3-N16R8에서 변경)

처음엔 ESP32-S3-N16R8로 시작했다가, **Raspberry Pi Pico WH**로 바꿈.
- WH = Pico W(RP2040 + CYW43 WiFi/BT 칩)에 핀 헤더가 미리 납땜된 버전, 전기적으론
  Pico W와 동일 — WiFi 있음.
- 일반 Pico/Pico 2(W 없는 버전)는 무전 칩 자체가 없어서 폰과 WiFi로 통신하는
  이번 목표엔 안 맞음 — 그래서 W가 꼭 있어야 함.
- 보드가 바뀌면서 이전 ESP-IDF 펌웨어는 전부 버리고 **Pico SDK (C/C++, ARM
  GCC 툴체인)** 기반으로 새로 작성함.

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

- `firmware/`: Pico SDK (v2.1.1, `lib/cyw43-driver` + `lib/lwip` 서브모듈 포함)
  기반 1단계 펌웨어 — WiFi 연결 후 USB 시리얼로 IP 출력, 온보드 LED(CYW43 칩에
  달린 LED, 일반 GPIO 아님) 깜빡임으로 생존 확인. 아직 HTTP 호출 없음 — 폰 앱
  쪽 로컬 서버가 아직 없어서.
- ARM GNU 툴체인(`arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi`)
  다운로드 진행 중 (`~/pico/`).
- WiFi 자격증명은 `firmware/main/wifi_config.h` (gitignored, `.h.example`이
  템플릿)에 로컬로만 저장 — 커밋 안 됨.

## 다음 단계

1. 툴체인 다운로드 완료 후 `cmake -S firmware -B firmware/build
   -DPICO_SDK_PATH=~/pico/pico-sdk -DPICO_TOOLCHAIN_PATH=<toolchain bin>`
   → `cmake --build firmware/build` 로 1단계 펌웨어 컴파일 확인.
2. 보드를 BOOTSEL 누른 채로 USB 연결 → `RPI-RP2` 드라이브에 `.uf2` 드래그
   (또는 `picotool load`) → 시리얼 모니터로 WiFi 연결 + IP 로그 확인.
3. AiChat 폰 앱에 로컬 HTTP 서버(같은 WiFi 안에서만 응답, 외부 포트포워딩 없음)
   추가 — 채팅 요청을 받아 온디바이스 모델로 답변.
4. 가젯이 폰의 로컬 IP로 HTTP 요청, 마이크 입력 → 폰에 텍스트/음성 전송 →
   응답 받기 → 스피커 출력 순서로 기능 확장.
