# AiChat — iOS (SwiftUI + llama.cpp)

Android 앱과 기능 동등한 iOS 버전. llama.cpp 공식 예제(`examples/llama.swiftui`)를 베이스로
데모 UI를 걷어내고 채팅 UI + 자동 모델 다운로드 + 날씨/정보 크롤링 + 대화 기록 저장을 추가함.

## ⚠️ 빌드 검증 상태 (중요)
이 환경엔 **전체 Xcode가 없음** (Command Line Tools만 있음 — `xcodebuild`/iOS SDK/시뮬레이터 없음).
전체 Xcode는 App Store 로그인(Apple ID)이 필요해서 헤드리스로 설치 불가능 — Android SDK/NDK처럼
공개 URL로 받을 수 없음.

실제로 검증한 것:
- `swiftc -typecheck`로 순수 Swift 로직 파일들(`ChatMessage`, `ChatHistory`, `WebInfo`,
  `DefaultModel`)은 **실제 컴파일러로 타입체크 통과** 확인함
- `ChatViewModel.swift`도 `LlamaContext`(C 모듈 의존이라 직접 체크 불가) 자리에 실제 API와
  동일한 시그니처의 스텁(stub) actor를 만들어 타입체크 → 이 과정에서 실제 버그 2개 발견/수정함
  (`n_len`을 액터 밖에서 직접 대입하려던 것 → `set_n_len()` 격리 메서드 추가, 메인 액터에서
  모델 로드가 블로킹되던 것 → `Task.detached`로 분리)
- `ChatView.swift`(SwiftUI)는 `@State`/`#Preview` 매크로가 bare `swiftc`에 매크로 플러그인이
  없어 전체 매크로 전개까지는 확인 못 함(Xcode 안에서만 가능) — 문법 자체는 표준 SwiftUI 패턴
- `.xcodeproj/project.pbxproj`: 새 파일 6개 추가, 삭제한 데모 파일 5개 참조 제거, 저장소
  레이아웃이 바뀌어 깨졌던 상대경로(`../../build-apple/llama.xcframework` 등) 수정.
  `plutil -lint`로 포맷 유효성 통과 + 스크립트로 댕글링(참조는 있는데 선언 없는) 오브젝트
  0개 확인 — 그래도 Xcode로 실제로 열어본 적은 없음

**못 한 것**: 실제 iOS 시뮬레이터/기기에서 빌드·실행·동작 확인. Xcode 설치 후 직접 열어서
Run 해봐야 최종 확인됨.

## 빌드 방법 (로컬에 Xcode 설치된 상태에서, 저장소 루트 기준)
```bash
# 1. llama.cpp를 xcframework로 빌드 (ios-app과 형제 디렉터리에 있어야 함)
cd llama.cpp
./build-xcframework.sh
cd ..

# 2. Xcode에서 열기
open ios-app/llama.swiftui.xcodeproj
```
Xcode에서:
1. `build-apple/llama.xcframework`를 프로젝트 네비게이터로 드래그&드롭
   ("Frameworks, Libraries, and Embedded Content"에 추가, Embed & Sign)
2. 시뮬레이터 또는 실기기 선택 후 ⌘R로 Run
   (실기기는 무료 Apple ID로도 7일짜리 서명 가능, 장기 배포는 유료 개발자 계정 필요)

## 구조
```
ios-app/
├── llama.cpp.swift/LibLlama.swift     # llama.cpp 공식 Swift 바인딩 (거의 원본 그대로, n_ctx만 8192로, set_n_len() 추가)
└── llama.swiftui/
    ├── llama_swiftuiApp.swift          # 앱 진입점 → ChatView()
    ├── Models/
    │   ├── ChatMessage.swift
    │   └── ChatViewModel.swift         # 다운로드/로드/멀티턴 프롬프트/스트리밍 생성 관리
    ├── Services/
    │   ├── DefaultModel.swift          # Qwen2.5-1.5B-Instruct Q4_K_M 자동 다운로드 (URLSessionDownloadTask, resumeData 재개)
    │   ├── WebInfo.swift                # 날씨(wttr.in)/검색(DuckDuckGo) — Android WebInfo.kt 포팅
    │   └── ChatHistory.swift            # Documents/chat_history.json 저장 — Android ChatHistory.kt 포팅
    └── UI/ChatView.swift                 # SwiftUI 채팅 화면
```

## Android 버전과의 차이
- 멀티턴 대화: 매 턴마다 전체 대화를 ChatML 포맷으로 재구성해 통째로 재처리함
  (Android는 네이티브 KV 캐시 증분 처리; iOS 쪽 `LibLlama.swift`는 그 기능이 없어 단순하지만
  정확한 방식 선택 — 긴 대화일수록 느려짐, `n_ctx=8192`가 한도)
- gguf 파일 수동 선택(SAF 피커에 해당하는 기능) 없음, 기본 모델 자동 다운로드만 지원
