# Raspberry Pi Pico WH 가젯 (사이드 프로젝트)

Meta의 "뮤즈 참(Muse Charm)"처럼, 폰 없이도 독립 실행되는 AI 전용 하드웨어를
목표로 함. AiChat 앱 본체와 같은 포지셔닝: **무한 토큰(API 요금 없음) + 완전
오프라인 온디바이스 AI** — 클라우드 서버/계정/로그인 전부 없음.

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
- `firmware/`: Pico SDK (v2.1.1, `lib/cyw43-driver` + `lib/lwip` 서브모듈 포함).
  아직 HTTP 호출 없음 — 폰 앱 쪽 로컬 서버가 아직 없어서.
- WiFi 자격증명은 `firmware/main/wifi_config.h` (gitignored, `.h.example`이
  템플릿)에 로컬로만 저장 — 커밋 안 됨.

## 다음 단계

1. AiChat 폰 앱에 로컬 HTTP 서버(같은 WiFi 안에서만 응답, 외부 포트포워딩 없음)
   추가 — 채팅 요청을 받아 온디바이스 모델로 답변.
2. 가젯이 폰의 로컬 IP로 HTTP 요청 → 조이스틱/버튼으로 질문 선택/입력 → LCD에
   답변 표시 순서로 기능 확장 (마이크가 캐리어 보드에 없어서, 음성 입력은 버튼
   UI로 대체하거나 별도 마이크 모듈 추가 필요).

## 빌드하는 법

```bash
export PICO_SDK_PATH=~/pico/pico-sdk
export PATH="$HOME/pico/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$HOME/pico/cmake-3.31.6-macos-universal/CMake.app/Contents/bin:$PATH"
cp firmware/main/wifi_config.h.example firmware/main/wifi_config.h  # 실제 값으로 수정
cmake -S firmware -B firmware/build
cmake --build firmware/build -j4
# -> firmware/build/main/aichat_gadget.uf2
```
