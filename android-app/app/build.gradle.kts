import java.io.ByteArrayOutputStream
import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.jetbrains.kotlin.android)
}

// Every prior release (through v1.13.0) was signed with the auto-generated Android debug
// keystore (DN "CN=Android Debug") because `release { signingConfig = signingConfigs.getByName
// ("debug") }` below used to point at it directly -- a release build sharing that signature is a
// well-known trigger for Play Protect / third-party scanners to flag an APK as suspicious (the
// debug keystore is meant for local development only, is routinely baked identically into shared
// CI/sandbox images, and its DN is the single most common signature seen across unrelated
// malware samples precisely because so many developers skip setting up real release signing).
// keystore.properties (gitignored, never committed) holds the real release key's location and
// passwords; its absence falls back to debug signing so a fresh clone without the keystore can
// still build, just not with the keystore release builds actually get published with.
val releaseKeystoreProps = rootProject.file("keystore.properties").let { f ->
    if (f.exists()) Properties().apply { load(f.inputStream()) } else null
}

/** "v1.1.0" (exactly on a tag) or "v1.1.0-3-gabcdef" (3 commits past it) -> "1.1.0". */
fun gitVersionName(): String {
    val out = ByteArrayOutputStream()
    return try {
        project.exec {
            commandLine("git", "describe", "--tags", "--always")
            standardOutput = out
        }
        out.toString().trim().removePrefix("v").substringBefore("-")
    } catch (e: Exception) {
        "1.0.0"
    }
}

/** "1.1.0" -> 10100, so release ordering (and Android's upgrade check) stays monotonic. */
fun versionCodeFor(name: String): Int {
    val parts = name.split(".").mapNotNull { it.toIntOrNull() }
    val (major, minor, patch) = Triple(parts.getOrElse(0) { 1 }, parts.getOrElse(1) { 0 }, parts.getOrElse(2) { 0 })
    return major * 10000 + minor * 100 + patch
}

val appVersionName = gitVersionName()
val appVersionCode = versionCodeFor(appVersionName)

android {
    namespace = "com.example.llama"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.example.llama.aichat"

        minSdk = 33
        targetSdk = 36

        versionCode = appVersionCode
        versionName = appVersionName

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        vectorDrawables {
            useSupportLibrary = true
        }
    }

    signingConfigs {
        if (releaseKeystoreProps != null) {
            create("release") {
                storeFile = rootProject.file(releaseKeystoreProps.getProperty("storeFile"))
                storePassword = releaseKeystoreProps.getProperty("storePassword")
                keyAlias = releaseKeystoreProps.getProperty("keyAlias")
                keyPassword = releaseKeystoreProps.getProperty("keyPassword")
            }
        }
    }
    buildTypes {
        debug {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(
                getDefaultProguardFile("proguard-android.txt"),
                "proguard-rules.pro"
            )
        }
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            signingConfig = if (releaseKeystoreProps != null) {
                signingConfigs.getByName("release")
            } else {
                logger.warn("keystore.properties not found -- falling back to debug signing. " +
                    "Releases built this way will keep tripping Play Protect / scanner warnings.")
                signingConfigs.getByName("debug")
            }
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }
    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

dependencies {
    implementation(libs.bundles.androidx)
    implementation(libs.material)

    implementation(project(":lib"))

    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.junit)
    androidTestImplementation(libs.androidx.espresso.core)
}
