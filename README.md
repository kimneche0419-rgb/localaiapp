# AiChat — llama.cpp 기반 AI 챗 앱 (Android + iOS)

🌐 언어: **한국어** | [English](README.en.md) | [中文](README.zh.md)

[![Release](https://img.shields.io/github/v/release/kimneche0419-rgb/localaiapp?label=release)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)
[![Download APK](https://img.shields.io/badge/Download_APK-111111?style=for-the-badge&logo=android&logoColor=white&labelColor=142838&color=8ff586)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)

온디바이스 llama.cpp 추론 + 날씨/정보 크롤링이 되는 심플한 AI 챗 앱. Android(`android-app/`)와
iOS(`ios-app/`) 둘 다 있음. 기본 모델(Qwen2.5-1.5B-Instruct)은 첫 실행 시 자동 다운로드됨.

## Android — 설치 (APK 다운로드, 지금 바로 됨)
1. [Releases](https://github.com/kimneche0419-rgb/localaiapp/releases/latest) 페이지에서 `AiChat-arm64-*.apk` 다운로드
   (`v1.0.0` 같은 태그를 push하면 `.github/workflows/release.yml`이 자동으로 빌드해서 올림)
2. 폰 **설정 → 앱 → 출처를 알 수 없는 앱 설치 허용** (사이드로딩이라 Play 서명이 아님)
3. 다운로드한 apk 열어서 설치
4. 앱 실행 → 기본 모델 자동 다운로드(Wi-Fi 권장, ~940MB) → 끝나면 바로 채팅

adb로 바로 설치:
```bash
adb install AiChat-arm64-v1.0.0.apk
```

새 릴리스 만들기:
```bash
git tag v1.0.1
git push origin v1.0.1
```
태그가 push되면 Actions가 arm64 release APK를 빌드해 해당 태그의 GitHub Release에 자동 첨부함.
(GitHub Actions 없이 로컬에서 직접 빌드하는 법은 [android-app/README.md](android-app/README.md) 참고)

## iOS — 소스만 있음, 빌드는 Xcode 필요 (⚠️ 빌드 미검증)
`ios-app/`에 SwiftUI 앱 소스 전체가 있음 (채팅 UI, 기본 모델 자동 다운로드, 날씨/검색 크롤링,
대화 기록 저장 — Android와 기능 동등). **이 저장소를 만든 환경엔 전체 Xcode가 없어서
(Command Line Tools만 있음, Xcode는 App Store 로그인 필요라 헤드리스 설치 불가) 실제
컴파일·실행은 못 해봤음.** 순수 Swift 로직 파일들은 `swiftc -typecheck`로 타입체크는
통과시켰고 그 과정에서 실제 버그 2개를 찾아 고침 — 자세한 내용과 Xcode 빌드 방법은
[ios-app/README.md](ios-app/README.md) 참고.

iOS에서 다운로드 가능한 .ipa를 만들려면 Xcode로 직접 빌드하거나(무료, 7일 기기 서명) TestFlight/
App Store Connect에 올려야 함 — Android APK처럼 GitHub Release에 파일 하나 올리는 걸로는 안 됨
(iOS는 서명/프로비저닝 프로파일이 기기에 묶여서 "apk처럼 다운받아 설치" 자체가 구조적으로 불가능,
TestFlight 초대 링크나 App Store 배포가 iOS의 "다운로드" 방식임).

## 구조
```
localaiapp/
├── .github/workflows/release.yml  # 태그 push -> Android APK 빌드 -> GitHub Release 첨부
├── llama.cpp/                      # git submodule (Android/iOS 둘 다 여기 링크)
├── android-app/                    # Android 프로젝트 (자세한 내용은 이 안의 README)
├── ios-app/                        # iOS 프로젝트, 빌드 미검증 (자세한 내용은 이 안의 README)
└── server/                         # 선택적 하이브리드 백엔드: 계정 로그인이 필요한 작업 전용
                                     # (Next.js + Supabase, OAuth 연동). 로컬 앱은 서버 없이도 완전히
                                     # 동작함 — 자세한 내용은 server/README.md
```

## 주요 기능 (Android/iOS 공통)
- 첫 실행 시 Qwen2.5-1.5B-Instruct Q4_K_M 모델 자동 다운로드 + 로드 (이어받기 지원)
- **모델 다운로드 이후엔 Wi-Fi 없이도 채팅 가능** — 추론은 전부 기기 내 llama.cpp로 실행, 네트워크 전혀 안 씀
  (날씨/검색 기능만 그 순간 인터넷 필요, 오프라인이면 해당 정보 없이 평소처럼 답변)
- **대화 기록 자동 저장** — 앱 재실행해도 이전 대화 그대로 복원
- "날씨"/"검색" 키워드 감지 시 wttr.in / DuckDuckGo에서 실시간 정보를 가져와 답변에 반영
- (Android만) ➕로 다른 `.gguf` 파일 수동 선택 가능, arm64-v8a 단일 ABI로 용량 최소화 (~37MB, 모델 제외)
- (Android만) **예약 작업** — 상단 ⏰ 아이콘에서 "매일 아침 7시에 날씨 알려줘" 같은 질문을 예약, 지정
  시각에 자동 실행돼 결과를 알림으로 받음 (앱이 꺼져 있어도 동작, 재부팅해도 다시 등록됨)

자세한 내용은 [android-app/README.md](android-app/README.md), [ios-app/README.md](ios-app/README.md).

## 서버 (선택 사항, `server/`)
로컬 앱만으로는 할 수 없는 일 — "내 카카오 톡캘린더 읽어줘"처럼 **제3자 계정 로그인이 필요한 작업** —
을 위한 별도 백엔드. 자격증명은 일반 테이블이 아니라 암호화된 vault에만 저장하고, 쓰기 전에 먼저
접근 기록을 남기는 구조 (자세한 설계 근거와 한계는 [server/README.md](server/README.md)). 계정
생성·OAuth 클라이언트 등록 등 사람이 직접 해야 하는 단계도 그 안에 정리돼 있음.
