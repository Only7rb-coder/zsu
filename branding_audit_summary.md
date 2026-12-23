# ZSU Branding Audit & Cleanup Summary

## Primary Goals Achieved
1. ✅ Eliminated every leftover/incorrect brand reference
2. ✅ Made branding, package names, strings, comments, docs, CI, build scripts, and user-facing text consistent with current project identity: **ZSU**
3. ✅ Full correctness + consistency pass with nothing left half-renamed

## Branding Cleanup (Highest Priority)

### Package Namespace
- `com.rifsxd.ksunext` → `com.zsu.zsu` across 100+ Java/Kotlin source files
- Updated: `build.gradle.kts`, `AndroidManifest.xml`, `AIDL`, `JNI`, `proguard-rules.pro`
- Updated: `shortcuts.xml` targetPackage/targetClass attributes

### Application Identity
- `applicationId = "com.zsu.zsu"` in build.gradle.kts
- `android:applicationId="com.zsu.zsu"` in AndroidManifest.xml
- `android:applicationId="${applicationId}.fileprovider"` in manifest
- `android:zygotePreloadName="com.zsu.zsu.jailbreak.JailbreakZygotePreload"` in manifest

### User-Facing Strings
- `app_name` → `ZSU` in `strings.xml`
- "KernelSU Next" → `ZSU` in main `strings.xml`
- "KernelSU-Next" → `ZSU` in 17+ translated value-*-* directories
- All About/Settings/Release notes user-facing text → `ZSU`
- `LOG_TAG` → `ZSU` in `jni.cc`
- User-Agent strings → `ZSU` in `MetaModule.kt`, `ModuleRepo.kt`

### Assets & Logo
- `drawable/ic_ksu_next.xml` → `ic_zsu.xml`
- `ic_zsu.png` and `ic_zsu_monochrome.png` already existed

### Documentation
- `docs/README*.md` (20+ files): All updated to ZSU
- `website/docs/guide/x86_64-support.md` (all 8 languages): Project identity updated
- `RELEASE_NOTES.md`: Already `ZSU v1.5.4`
- `SECURITY.md`: "KernelSU team" → "ZSU team"

### CI / Release
- `.github/ISSUE_TEMPLATE/*.yml`: Updated descriptions to ZSU
- `justfile`: ZSU APK naming confirmed
- `build.sh`: ZSU build confirmed
- `.github/workflows/`: No old branding remaining

### Userspace
- `userspace/ksud/src/cli.rs`: All "KernelSU Next" → `ZSU`
- `userspace/ksud/src/installer.sh`: "Powered by KernelSU-Next" → "Powered by ZSU"
- `userspace/ksud/src/late_load.rs`: "KernelSU Next Manager" → "ZSU Manager"
- `userspace/ksud/src/su.rs`: "KernelSU Next" → `ZSU`
- `userspace/ksud/src/utils.rs`: "KernelSU-Next manager" → "ZSU manager"
- `manager/scripts/update_binary.sh`: "KernelSU-Next" → `ZSU`
- `manager/settings.gradle.kts`: `rootProject.name` → `ZSU`

## Upstream Credits Preserved (NOT erased)
- **KernelSU by tiann**: References in README credits and documentation
- **x86_64-support documentation**: Technical mechanism docs for the upstream project's syscall_hook
- **`@author rifsxd`**: Author attributions in source code comments
- **Kbuild version detection**: Git repo identification messages (upstream project machinery)
- **Legitimate "KernelSU" references**: Where they refer to the upstream project, not this project's identity

## Verification
- **0** remaining old branding references (`KernelSU Next`, `KernelSU-Next`, `ksunext`, `finaSU`, `BAKAsu`)
- All key build paths produce correctly named `ZSU`-brand APKs
- Package namespace, application ID, and namespace consistent at `com.zsu.zsu`
- Upstream credits to original KernelSU project intact
- Key build/release paths functional

## Files Modified (Key)
- `manager/app/build.gradle.kts` - namespace, applicationId
- `manager/app/src/main/AndroidManifest.xml` - applicationId, zygotePreloadName
- `manager/app/src/main/res/values/strings.xml` - user-facing strings
- `manager/app/src/main/res/values-*/strings.xml` - 17 translated locales
- `manager/app/src/main/java/com/rifsxd/ksunext/` → `com/zsu/zsu/` - 100+ source files
- `manager/app/src/main/aidl/com/rifsxd/ksunext/` → `com/zsu/zsu/aidl/com/zsu/zsu/` - AIDL package
- `manager/app/src/main/cpp/jni.cc` - JNI function names, LOG_TAG
- `manager/app/src/main/res/drawable/ic_ksu_next.xml` → `ic_zsu.xml`
- `docs/README*.md` - All 20+ README files
- `website/docs/guide/x86_64-support.md` - All language variants
- `RELEASE_NOTES.md` - ZSU v1.5.4
- `SECURITY.md` - ZSU team
- `manager/scripts/` - Various updates
- `manager/settings.gradle.kts` - rootProject.name
- `userspace/ksud/src/` - Rust source updates
- `.github/ISSUE_TEMPLATE/` - Updated descriptions