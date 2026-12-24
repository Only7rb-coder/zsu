@file:Suppress("UnstableApiUsage")

import com.android.build.gradle.internal.api.BaseVariantOutputImpl
import com.android.build.gradle.tasks.PackageAndroidArtifact
import org.gradle.api.tasks.Copy
import org.gradle.api.tasks.Exec
import org.gradle.api.tasks.testing.Test
import java.util.Properties

plugins {
    alias(libs.plugins.agp.app)
    alias(libs.plugins.kotlin)
    alias(libs.plugins.compose.compiler)
    alias(libs.plugins.ksp)
    alias(libs.plugins.lsplugin.apksign)
    id("kotlin-parcelize")
}

val managerVersionCode: Int by rootProject.extra
val managerVersionName: String by rootProject.extra

apksign {
    storeFileProperty = "KEYSTORE_FILE"
    storePasswordProperty = "KEYSTORE_PASSWORD"
    keyAliasProperty = "KEY_ALIAS"
    keyPasswordProperty = "KEY_PASSWORD"
}

android {
    namespace = "com.zsu.zsu"

    testOptions {
        unitTests.isIncludeAndroidResources = true
    }

    defaultConfig {
        // zsu private fork: unique app identity (GUI/code stays identical)
        applicationId = "com.zsu.zsu"
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    buildFeatures {
        aidl = true
        buildConfig = true
        compose = true
        prefab = true
    }

    kotlinOptions {
        jvmTarget = "21"
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
        resources {
            // https://stackoverflow.com/a/58956288
            // It will break Layout Inspector, but it's unused for release build.
            excludes += "META-INF/*.version"
            // https://github.com/Kotlin/kotlinx.coroutines?tab=readme-ov-file#avoiding-including-the-debug-infrastructure-in-the-resulting-apk
            excludes += "DebugProbesKt.bin"
            // https://issueantenna.com/repo/kotlin/kotlinx.coroutines/issues/3158
            excludes += "kotlin-tooling-metadata.json"
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }

    sourceSets["main"].jniLibs.srcDir(layout.buildDirectory.dir("generated/ghostlock-jni"))
    sourceSets["main"].assets.srcDir(
        rootProject.layout.projectDirectory.dir("ghostlock/build/dirtywrap-assets"),
    )

    applicationVariants.all {
        outputs.forEach {
            val output = it as BaseVariantOutputImpl
            output.outputFileName = "ZSU_${managerVersionName}_${managerVersionCode}-$name.apk"
        }
        kotlin.sourceSets {
            getByName(name) {
                kotlin.srcDir("build/generated/ksp/$name/kotlin")
            }
        }
    }

    // https://stackoverflow.com/a/77745844
    tasks.withType<PackageAndroidArtifact> {
        doFirst { appMetadata.asFile.orNull?.writeText("") }
    }

    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }

    androidResources {
        generateLocaleConfig = true
    }

    testOptions {
        unitTests.all {
            it.jvmArgs("--add-exports", "java.base/jdk.internal.access=ALL-UNNAMED")
        }
    }
}

ksp {
    arg("compose-destinations.defaultTransitions", "none")
}

tasks.register<Copy>("mergeScripts") {
    into("${project.projectDir}/src/main/resources/META-INF/com/google/android")
    from(rootProject.file("scripts/update_binary.sh")) {
        rename { "update-binary" }
    }
    from(rootProject.file("scripts/updater_script.sh")) {
        rename { "updater-script" }
    }
}

val ghostlockDir = rootProject.file("ghostlock")
val ghostlockBinary = ghostlockDir.resolve("build/native/ghostlock")
val ghostlockExtractDir = ghostlockDir.resolve("tools/extract_rs")
val ghostlockExtractBinary = ghostlockDir.resolve(
    "build/extract/aarch64-linux-android/release/lsprivilege-extract",
)

val ghostlockProperties = Properties().apply {
    rootProject.file("local.properties").takeIf(File::isFile)?.inputStream()?.use { load(it) }
}
val ghostlockSdkDir = ghostlockProperties.getProperty("sdk.dir")
    ?: System.getenv("ANDROID_HOME")
    ?: System.getenv("ANDROID_SDK_ROOT")
val ghostlockNdkDir = (
    System.getenv("ANDROID_NDK_HOME")
        ?: System.getenv("ANDROID_NDK_ROOT")
        ?: ghostlockProperties.getProperty("ndk.dir")
        ?: ghostlockSdkDir?.let { File(it, "ndk/${libs.versions.ndk.get()}").absolutePath }
    )?.let(::File)
val ghostlockHost = when {
    System.getProperty("os.name").lowercase().contains("windows") -> "windows-x86_64"
    System.getProperty("os.name").lowercase().contains("mac") -> "darwin-x86_64"
    else -> "linux-x86_64"
}
val ghostlockIsWindows = System.getProperty("os.name").lowercase().contains("windows")
val ghostlockNdkBin = ghostlockNdkDir?.resolve("toolchains/llvm/prebuilt/$ghostlockHost/bin")
val ghostlockClang34 = ghostlockNdkBin?.resolve(
    if (ghostlockIsWindows) "aarch64-linux-android34-clang.cmd" else "aarch64-linux-android34-clang",
)
val ghostlockLlvmAr = ghostlockNdkBin?.resolve(if (ghostlockIsWindows) "llvm-ar.exe" else "llvm-ar")
val ghostlockLlvmStrip = ghostlockNdkBin?.resolve(
    if (ghostlockIsWindows) "llvm-strip.exe" else "llvm-strip",
)

tasks.register<Exec>("buildGhostlockNative") {
    workingDir(ghostlockDir)
    commandLine("make", "ghostlock", "API=35")
    ghostlockNdkDir?.let {
        environment("ANDROID_NDK_HOME", it.absolutePath)
        environment("NDK_ROOT", it.absolutePath)
    }
    inputs.files(fileTree(ghostlockDir) {
        include("Makefile")
        include("src/Makefile")
        include("src/.clang-tidy")
        include("src/**/*.c")
        include("src/**/*.h")
        include("src/**/*.cpp")
        include("src/**/*.hpp")
    })
    outputs.file(ghostlockBinary)
}

tasks.register<Copy>("packageGhostlockNative") {
    dependsOn("buildGhostlockNative")
    from(ghostlockBinary)
    into(layout.buildDirectory.dir("generated/ghostlock-jni/arm64-v8a"))
    rename { "libghostlock.so" }
    doLast {
        val strip = ghostlockLlvmStrip ?: throw GradleException("NDK llvm-strip is unavailable")
        val packaged = layout.buildDirectory.file(
            "generated/ghostlock-jni/arm64-v8a/libghostlock.so",
        ).get().asFile
        val exitCode = ProcessBuilder(strip.absolutePath, "--strip-all", packaged.absolutePath)
            .inheritIO()
            .start()
            .waitFor()
        check(exitCode == 0) { "llvm-strip failed with $exitCode" }
    }
}

tasks.register<Exec>("buildGhostlockExtract") {
    workingDir(ghostlockExtractDir)
    commandLine("cargo", "build", "--release", "--locked", "--target", "aarch64-linux-android")
    environment("CARGO_TARGET_DIR", ghostlockDir.resolve("build/extract").absolutePath)
    ghostlockClang34?.let {
        environment("CC_aarch64_linux_android", it.absolutePath)
        environment("CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER", it.absolutePath)
    }
    ghostlockLlvmAr?.let { environment("AR_aarch64_linux_android", it.absolutePath) }
    environment("RUSTFLAGS", "-C force-unwind-tables=no -C link-arg=-Wl,--icf=all")
    inputs.files(
        fileTree(ghostlockExtractDir) { include("src/**/*.rs") },
        ghostlockExtractDir.resolve("Cargo.toml"),
        ghostlockExtractDir.resolve("Cargo.lock"),
    )
    outputs.file(ghostlockExtractBinary)
}

tasks.register<Copy>("packageGhostlockExtract") {
    dependsOn("buildGhostlockExtract")
    from(ghostlockExtractBinary)
    into(layout.buildDirectory.dir("generated/ghostlock-jni/arm64-v8a"))
    rename { "libextract.so" }
}

tasks.named("preBuild") {
    dependsOn("mergeScripts")
}

tasks.withType<Test>().configureEach {
    dependsOn(":profile-core:exportKernelProfiles")
}

tasks.matching { task ->
    (task.name.startsWith("merge") && task.name.endsWith("JniLibFolders")) ||
        (task.name.startsWith("merge") && task.name.endsWith("NativeLibs"))
}.configureEach {
    dependsOn("packageGhostlockNative")
    dependsOn("packageGhostlockExtract")
}

dependencies {
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.navigation.compose)

    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.compose.material.icons.extended)
    implementation(libs.androidx.compose.material)
    implementation(libs.androidx.compose.material3)
    implementation(libs.androidx.compose.ui)
    implementation(libs.androidx.compose.ui.tooling.preview)

    debugImplementation(libs.androidx.compose.ui.test.manifest)
    debugImplementation(libs.androidx.compose.ui.tooling)

    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.lifecycle.runtime.ktx)
    implementation(libs.androidx.lifecycle.viewmodel.compose)

    implementation(libs.compose.destinations.core)
    ksp(libs.compose.destinations.ksp)

    implementation(libs.com.github.topjohnwu.libsu.core)
    implementation(libs.com.github.topjohnwu.libsu.service)
    implementation(libs.com.github.topjohnwu.libsu.io)

    implementation(libs.dev.rikka.rikkax.parcelablelist)

    implementation(libs.io.coil.kt.coil.compose)

    implementation(libs.kotlinx.coroutines.core)

    implementation(libs.me.zhanghai.android.appiconloader.coil)

    implementation(libs.sheet.compose.dialogs.core)
    implementation(libs.sheet.compose.dialogs.list)
    implementation(libs.sheet.compose.dialogs.input)

    implementation(libs.markdown)
    implementation(libs.androidx.webkit)

    implementation(libs.lsposed.cxx)

    implementation(libs.mmrl.ui)

    implementation(project(":profile-core"))
    implementation("com.typesafe:config:1.4.9")
    implementation("org.apache.commons:commons-compress:1.28.0")
    implementation("dev.rikka.shizuku:api:13.1.5")
    implementation("dev.rikka.shizuku:provider:13.1.5")
    testImplementation("junit:junit:4.13.2")
    testImplementation("androidx.test:core:1.7.0")
    testImplementation("org.robolectric:robolectric:4.17")
}
