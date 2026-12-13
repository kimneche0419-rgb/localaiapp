# AiChat — llama.cpp 기반 안드로이드 챗 앱

llama.cpp 공식 Android 예제(`examples/llama.android`)를 가져와, 형제 디렉터리로 clone한
`../llama.cpp` 소스를 링크하도록 CMake 경로만 조정한 프로젝트입니다.

## 구조
```
localamma/
├── llama.cpp/        # shallow clone (JNI가 add_subdirectory로 링크)
└── android-app/       # 이 Android 프로젝트
    ├── app/           # UI (MainActivity, RecyclerView 채팅 화면)
    └── lib/           # InferenceEngine (Kotlin) + JNI(ai_chat.cpp) → libllama 빌드
```

## 동작
1. 첫 실행 시 자동으로 기본 모델(`Qwen2.5-1.5B-Instruct-Q4_K_M.gguf`, ~940MB)을 Hugging Face에서
   다운로드해 앱 내부 저장소(`filesDir/models`)에 저장 (`DefaultModel.kt`, 재실행 시 재다운로드 안 함, 이어받기 지원)
2. 다운로드/로딩 진행 상황이 상단 텍스트와 입력창 힌트에 실시간 표시, 끝나면 바로 채팅 가능
3. FAB(➕)로 다른 `.gguf` 파일을 수동 선택해 교체도 가능 (SAF 파일 피커 → `GgufMetadataReader` 파싱 → 복사 → 로드)
4. 입력창에 메시지 입력 → FAB(전송) → 토큰 스트리밍으로 답변이 채팅 버블에 실시간 표시
5. "날씨"/"검색" 등 키워드가 있으면 `WebInfo.kt`가 wttr.in/DuckDuckGo에서 실시간 정보를 가져와
   프롬프트에 끼워 넣고 모델이 그 정보를 바탕으로 답변 (`MainActivity.handleUserInput`)
6. 상단 ⏰ 아이콘 → 예약 작업 화면(`schedule/ScheduledTasksActivity`): 특정 시각(매일 반복 또는
   한 번)에 프롬프트를 AI에게 자동으로 보내고, 결과를 알림으로 받음
   - `AlarmManager`(exact alarm, 권한 없으면 자동으로 inexact로 폴백)로 예약
   - 알람이 울리면 `AlarmReceiver` → `ScheduledTaskService`(foreground service, 앱이 꺼져 있어도 동작)가
     모델을 로드(없으면 자동 다운로드)하고 추론 실행 → 결과를 알림으로 표시 + 채팅 기록에도 추가
   - 재부팅 시 `BootReceiver`가 예약을 다시 등록 (AlarmManager는 재부팅하면 알람이 날아감)

## 빌드 결과물
- `dist/AiChat-arm64-release.apk` (37MB, debug 키로 서명돼 바로 사이드로딩 설치 가능)
- `adb install dist/AiChat-arm64-release.apk` 또는 같은 Wi-Fi에서 `python3 -m http.server`로 폰에 내려받기

## 빌드 방법
툴체인은 `/Users/jang-joseph/android-toolchain`에 이미 설치됨 (JDK17, SDK, NDK `29.0.13113456`, CMake `3.31.6`):
```bash
cd android-app
export JAVA_HOME="/Users/jang-joseph/android-toolchain/jdk-17.0.13+11/Contents/Home"
export ANDROID_HOME="/Users/jang-joseph/android-toolchain/sdk"
export PATH="$JAVA_HOME/bin:$PATH"
./gradlew assembleRelease
# 결과: app/build/outputs/apk/release/app-release.apk
```
Android Studio로 열고 싶으면 `android-app/` 폴더 자체를 "Open" (최상위 `localamma`가 아님).
