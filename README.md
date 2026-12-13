# AiChat — llama.cpp 기반 안드로이드 챗 앱

[![Release](https://img.shields.io/github/v/release/kimneche0419-rgb/localaiapp?label=release)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)
[![Download APK](https://img.shields.io/badge/Download_APK-111111?style=for-the-badge&logo=android&logoColor=white&labelColor=142838&color=8ff586)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)

온디바이스 llama.cpp 추론 + 날씨/정보 크롤링이 되는 심플한 안드로이드 AI 챗 앱.
기본 모델(Qwen2.5-1.5B-Instruct)은 첫 실행 시 자동 다운로드됨.

## 설치 (APK 다운로드)
1. [Releases](https://github.com/kimneche0419-rgb/localaiapp/releases/latest) 페이지에서 `AiChat-arm64-*.apk` 다운로드
   (`v1.0.0` 같은 태그를 push하면 `.github/workflows/release.yml`이 자동으로 빌드해서 올림)
2. 폰 **설정 → 앱 → 출처를 알 수 없는 앱 설치 허용** (사이드로딩이라 Play 서명이 아님)
3. 다운로드한 apk 열어서 설치
4. 앱 실행 → 기본 모델 자동 다운로드(Wi-Fi 권장, ~940MB) → 끝나면 바로 채팅

adb로 바로 설치:
```bash
adb install AiChat-arm64-v1.0.0.apk
```

## 새 릴리스 만들기
```bash
git tag v1.0.0
git push origin v1.0.0
```
태그가 push되면 Actions가 arm64 release APK를 빌드해 해당 태그의 GitHub Release에 자동 첨부함.
(GitHub Actions 없이 로컬에서 직접 빌드하는 법은 [android-app/README.md](android-app/README.md) 참고)

## 구조
```
localamma/
├── .github/workflows/release.yml  # 태그 push -> APK 빌드 -> GitHub Release 첨부
├── llama.cpp/                      # git submodule (JNI가 add_subdirectory로 링크)
└── android-app/                    # Android 프로젝트 본체 (자세한 내용은 이 안의 README)
```

## 주요 기능
- 첫 실행 시 Qwen2.5-1.5B-Instruct Q4_K_M 모델 자동 다운로드 + 로드 (이어받기 지원)
- **모델 다운로드 이후엔 Wi-Fi 없이도 채팅 가능** — 추론은 전부 기기 내 llama.cpp로 실행, 네트워크 전혀 안 씀
  (날씨/검색 기능만 그 순간 인터넷 필요, 오프라인이면 해당 정보 없이 평소처럼 답변)
- **대화 기록 자동 저장** — 앱 재실행해도 이전 대화 그대로 복원 (`ChatHistory.kt`, 기기 내부 저장소에 JSON으로 저장)
- ➕로 다른 `.gguf` 파일 수동 선택도 가능
- "날씨"/"검색" 키워드 감지 시 wttr.in / DuckDuckGo에서 실시간 정보를 가져와 답변에 반영
- arm64-v8a 단일 ABI, MinSizeRel, 심볼 스트립 등으로 용량 최소화 (~37MB, 모델 제외)

자세한 빌드/아키텍처 설명은 [android-app/README.md](android-app/README.md).
