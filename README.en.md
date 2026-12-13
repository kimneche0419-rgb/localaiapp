# AiChat — llama.cpp-based AI Chat App (Android + iOS)

🌐 Language: [한국어](README.md) | **English** | [中文](README.zh.md)

[![Release](https://img.shields.io/github/v/release/kimneche0419-rgb/localaiapp?label=release)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)
[![Download APK](https://img.shields.io/badge/Download_APK-111111?style=for-the-badge&logo=android&logoColor=white&labelColor=142838&color=8ff586)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)

A simple AI chat app with on-device llama.cpp inference plus weather/info crawling. Both
Android (`android-app/`) and iOS (`ios-app/`) are included. The default model
(Qwen2.5-1.5B-Instruct) downloads itself on first launch.

## Android — Install (APK download, works right now)
1. Download `AiChat-arm64-*.apk` from [Releases](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)
   (pushing a tag like `v1.0.0` makes `.github/workflows/release.yml` build and attach it automatically)
2. On your phone: **Settings → Apps → Allow install from unknown sources** (it's sideloaded, not Play-signed)
3. Open the downloaded apk and install
4. Launch the app → the default model downloads automatically (Wi-Fi recommended, ~940MB) → chat once it's done

Install straight via adb:
```bash
adb install AiChat-arm64-v1.0.0.apk
```

Cutting a new release:
```bash
git tag v1.0.1
git push origin v1.0.1
```
Pushing the tag makes Actions build the arm64 release APK and attach it to that tag's GitHub Release.
(For building locally without GitHub Actions, see [android-app/README.md](android-app/README.md).)

## iOS — Source only, needs Xcode to build (⚠️ build unverified)
`ios-app/` has the full SwiftUI app source (chat UI, default-model auto-download, weather/search
crawling, chat history persistence — feature-parity with Android). **The environment this repo was
built in has no full Xcode** (Command Line Tools only; Xcode needs an App Store login, so it can't
be installed headlessly), **so the actual compile/run was never verified.** The pure-Swift logic
files were type-checked with `swiftc -typecheck`, which caught and fixed two real bugs along the
way — see [ios-app/README.md](ios-app/README.md) for details and build instructions.

Getting a downloadable .ipa requires building with Xcode yourself (free, 7-day device signing) or
publishing via TestFlight/App Store Connect — unlike the Android APK, a single file on a GitHub
Release doesn't work for iOS (signing/provisioning profiles are tied to the device, so "download
and install like an apk" is structurally impossible on iOS; TestFlight invite links or an App Store
listing are iOS's equivalent of "download").

## Structure
```
localaiapp/
├── .github/workflows/release.yml  # tag push -> build Android APK -> attach to GitHub Release
├── llama.cpp/                      # git submodule (both Android and iOS link against this)
├── android-app/                    # Android project (see its own README for details)
└── ios-app/                        # iOS project, build unverified (see its own README for details)
```

## Key features (shared across Android/iOS)
- Downloads and loads the default Qwen2.5-1.5B-Instruct Q4_K_M model on first launch (resumable)
- **Chat works offline once the model is downloaded** — inference runs entirely on-device via
  llama.cpp, no network at all (only the weather/search feature needs internet at that moment;
  offline, it just answers normally without that extra info)
- **Chat history is saved automatically** — previous conversation is restored after relaunch
- Detects "weather"/"search" keywords and pulls live info from wttr.in / DuckDuckGo into the answer
- (Android only) ➕ lets you pick a different `.gguf` file manually; arm64-v8a single ABI keeps
  the app small (~37MB, excluding the model)
- (Android only) **Scheduled tasks** — the ⏰ icon at the top lets you schedule a prompt like
  "tell me the weather every morning at 7" to run automatically at that time and notify you with
  the result (works even if the app is closed, re-arms itself after a reboot)

See [android-app/README.md](android-app/README.md) and [ios-app/README.md](ios-app/README.md) for more.
