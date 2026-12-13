import java.io.ByteArrayOutputStream

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.jetbrains.kotlin.android)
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
            signingConfig = signingConfigs.getByName("debug")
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
