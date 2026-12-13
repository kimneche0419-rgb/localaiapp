# AiChat — 基于 llama.cpp 的 AI 聊天应用 (Android + iOS)

🌐 语言: [한국어](README.md) | [English](README.en.md) | **中文**

[![Release](https://img.shields.io/github/v/release/kimneche0419-rgb/localaiapp?label=release)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)
[![Download APK](https://img.shields.io/badge/Download_APK-111111?style=for-the-badge&logo=android&logoColor=white&labelColor=142838&color=8ff586)](https://github.com/kimneche0419-rgb/localaiapp/releases/latest)

一个简单的 AI 聊天应用，支持端侧 llama.cpp 推理，并能爬取天气/信息。Android(`android-app/`)
和 iOS(`ios-app/`) 版本都有。默认模型(Qwen2.5-1.5B-Instruct)首次启动时会自动下载。

## Android — 安装（下载 APK，现在就能用）
1. 在 [Releases](https://github.com/kimneche0419-rgb/localaiapp/releases/latest) 页面下载 `AiChat-arm64-*.apk`
   （推送 `v1.0.0` 这样的标签后，`.github/workflows/release.yml` 会自动构建并附加上去）
2. 手机 **设置 → 应用 → 允许安装未知来源应用**（这是旁加载安装，不是 Play 签名）
3. 打开下载的 apk 进行安装
4. 启动应用 → 自动下载默认模型（建议用 Wi-Fi，约 940MB）→ 下载完成即可聊天

直接用 adb 安装：
```bash
adb install AiChat-arm64-v1.0.0.apk
```

发布新版本：
```bash
git tag v1.0.1
git push origin v1.0.1
```
推送标签后，Actions 会自动构建 arm64 release APK 并附加到对应标签的 GitHub Release 上。
（不用 GitHub Actions、在本地直接构建的方法见 [android-app/README.md](android-app/README.md)）

## iOS — 只有源代码，需要 Xcode 才能构建（⚠️ 构建未经验证）
`ios-app/` 中有完整的 SwiftUI 应用源码（聊天界面、默认模型自动下载、天气/搜索信息爬取、
聊天记录保存 — 功能与 Android 版对等）。**搭建这个仓库的环境里没有完整版 Xcode**
（只有 Command Line Tools；Xcode 需要登录 App Store，所以无法无头安装），**所以实际的
编译、运行都没能验证过。** 纯 Swift 逻辑文件已经用 `swiftc -typecheck` 做了类型检查，
过程中发现并修复了两个真实的 bug — 详细内容和 Xcode 构建方法见
[ios-app/README.md](ios-app/README.md)。

要生成可下载的 .ipa，需要自己用 Xcode 构建（免费账号可做 7 天设备签名），或者发布到
TestFlight / App Store Connect — 和 Android 的 APK 不同，iOS 没法像 GitHub Release 挂一个文件
那样直接用（iOS 的签名/描述文件是绑定设备的，"像 apk 一样下载安装"在结构上就不可能，
TestFlight 邀请链接或 App Store 上架才是 iOS 对应的"下载"方式）。

## 项目结构
```
localaiapp/
├── .github/workflows/release.yml  # 推送标签 -> 构建 Android APK -> 附加到 GitHub Release
├── llama.cpp/                      # git 子模块（Android、iOS 都链接这个）
├── android-app/                    # Android 项目（详细内容见其中的 README）
└── ios-app/                        # iOS 项目，构建未验证（详细内容见其中的 README）
```

## 主要功能（Android/iOS 通用）
- 首次启动自动下载并加载 Qwen2.5-1.5B-Instruct Q4_K_M 模型（支持断点续传）
- **模型下载完成后无需 Wi-Fi 也能聊天** — 推理完全在设备端通过 llama.cpp 运行，完全不用网络
  （只有天气/搜索功能在那一刻需要联网，离线时就正常回答，只是没有那部分额外信息）
- **自动保存聊天记录** — 重新打开应用也能恢复之前的对话
- 检测到"天气"/"搜索"关键词时，会从 wttr.in / DuckDuckGo 获取实时信息并写进回答里
- （仅 Android）➕ 可手动选择其他 `.gguf` 文件；单一 arm64-v8a 架构让应用体积更小
  （约 37MB，不含模型）
- （仅 Android）**定时任务** — 顶部的 ⏰ 图标可以预约诸如"每天早上 7 点告诉我天气"这样的
  问题，到点自动执行并通过通知告知结果（应用关闭也能运行，重启手机后会重新注册）

更多细节见 [android-app/README.md](android-app/README.md) 和 [ios-app/README.md](ios-app/README.md)。
