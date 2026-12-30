# ESP32-S3-N16R8 가젯 (사이드 프로젝트)

Meta의 "뮤즈 참(Muse Charm)"처럼, 폰 없이도 독립 실행되는 AI 전용 하드웨어를
목표로 함. 다만 Meta의 뮤즈 서버/계정에 묶이지 않고, 클라우드 서버도 전혀 없이
**철저히 로컬**로만 동작하도록 만든다 (AiChat 앱 본체와 같은 방향).

## 보드

연결된 실제 보드 확인 완료 (`esptool.py chip_id` / `flash_id`):
- 칩: ESP32-S3 (QFN56, rev v0.2)
- 플래시: 16 MB
- PSRAM: 8 MB Octal — 정확히 **ESP32-S3-N16R8** 변형과 일치
- 포트: `/dev/cu.usbmodem1101`

## 왜 Meta의 `muse-gadget-sdk`를 그대로 안 쓰는가

`esp32-muse/muse-gadget-sdk/` 에 Meta의 오픈소스 ESP32 펌웨어를 레퍼런스용으로
클론해둠 (Apache-2.0). 이 보드들(Waveshare AMOLED 등)과 똑같은 칩(N16R8)을 쓰지만,
네트워킹 계층이 Meta 계정 전용 Noise 암호화 프로토콜 + `api.muse.ai` VM API에
묶여 있음 (`components/muse/muse_server_hosts.h`) — 그대로 쓰면 "우리 로컬 AI"가
아니라 "Meta 생태계 위의 또 다른 클라이언트"가 됨.

그래서 **`firmware/`에 독립 펌웨어를 새로 작성** 중. UI/디스플레이/마이크
드라이버는 필요해지면 `muse-gadget-sdk`의 보드 지원 코드를 참고하되, 네트워킹은
클라우드 없이 작성함.

## 아키텍처 (클라우드 서버 없음)

이전에 있던 `server/` (Vercel + Neon 하이브리드 백엔드, 계정 로그인 포함)는
제거함 — AiChat 전체를 "완전 로컬"로 되돌리기로 했기 때문. 이 가젯도 같은
원칙을 따름: **ESP32는 클라우드가 아니라 사용자의 폰과 직접 통신**한다.

```
[ESP32-S3-N16R8] --같은 WiFi LAN--> [AiChat 폰 앱의 로컬 HTTP 서버] --> 온디바이스 llama.cpp
```

계정도, 로그인도, 외부 서버도 없음 — 가젯과 폰이 전부인 사람의 집 WiFi 안에서만
동작.

## 현재 상태

- `firmware/`: 1단계 — WiFi 연결 + 임시 호스트(`example.com`)에 HTTPS GET,
  로그에 응답 코드 출력. 연결 자체만 증명하는 단계, 아직 폰 앱 쪽 로컬 서버가
  없어서 임시 타겟으로 해둠.
- ESP-IDF v6.0.3 툴체인 설치 진행 중 (`~/esp/esp-idf`).
- 실제 보드가 USB로 연결되어 있어 `esptool`로 직접 확인/플래시 가능.

## 다음 단계

1. ESP-IDF 설치 완료 후 `idf.py build` 로 1단계 펌웨어 컴파일 확인.
2. 실제 보드에 플래시 (`idf.py -p /dev/cu.usbmodem1101 flash monitor`) 후
   WiFi 연결 + 연결 자체를 검증.
3. AiChat 폰 앱에 로컬 HTTP 서버(같은 WiFi 안에서만 응답, 외부 포트포워딩 없음)
   추가 — 채팅 요청을 받아 온디바이스 모델로 답변.
4. 가젯의 타겟 호스트를 폰의 로컬 IP로 변경, 마이크 입력 → 폰에 텍스트/음성
   전송 → 응답 받기 → 스피커 출력 순서로 기능 확장.
