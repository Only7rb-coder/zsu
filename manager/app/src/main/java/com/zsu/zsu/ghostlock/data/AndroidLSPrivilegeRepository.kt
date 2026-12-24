package com.zsu.zsu.ghostlock.data

import android.annotation.SuppressLint
import android.content.ContentValues
import android.content.Context
import android.os.Build
import android.provider.MediaStore
import androidx.core.content.edit
import androidx.core.net.toUri
import com.zsu.zsu.BuildConfig
import com.zsu.zsu.ghostlock.GhostlockAutoMode
import com.zsu.zsu.ghostlock.GhostlockKernelRelease
import com.zsu.zsu.ghostlock.GhostlockOperationLock
import com.zsu.zsu.ghostlock.data.ManagerScanner
import com.zsu.zsu.ghostlock.data.ota.OtaPayloadExtractor
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.profile.BackendCapabilities
import com.zsu.zsu.ghostlock.data.profile.BackendRegistry
import com.zsu.zsu.ghostlock.data.profile.Cve2026_43499Spec
import com.zsu.zsu.ghostlock.data.profile.DeviceFacts
import com.zsu.zsu.ghostlock.data.profile.ProbeOrchestrator
import com.zsu.zsu.ghostlock.data.profile.ProbeOutcome
import com.zsu.zsu.ghostlock.data.profile.StrategyCandidate
import com.zsu.zsu.ghostlock.data.profile.StrategyDescriptor
import com.zsu.zsu.ghostlock.data.profile.StrategyRanker
import com.zsu.zsu.ghostlock.data.profile.StrategyTier
import com.zsu.zsu.ghostlock.domain.model.CpuPair
import com.zsu.zsu.ghostlock.domain.model.DebugSettings
import com.zsu.zsu.ghostlock.domain.model.KernelSnapshot
import com.zsu.zsu.ghostlock.domain.model.OffsetCandidate
import com.zsu.zsu.ghostlock.domain.model.OffsetImportResult
import com.zsu.zsu.ghostlock.domain.model.ParseResult
import com.zsu.zsu.ghostlock.domain.model.ProfileConfig
import com.zsu.zsu.ghostlock.domain.model.StrategySummary
import com.zsu.zsu.ghostlock.domain.model.SupportState
import com.zsu.zsu.ghostlock.domain.model.UserProfileFile
import com.zsu.zsu.ghostlock.domain.repository.LSPrivilegeRepository
import com.zsu.zsu.ghostlock.domain.repository.ProfileConfigController
import com.zsu.zsu.ghostlock.shizuku.ShizukuExploitRunner
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runInterruptible
import kotlinx.coroutines.withContext
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.RandomAccessFile
import java.nio.charset.StandardCharsets
import java.util.Locale
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference

/** Android implementation of the domain repository. All platform I/O lives here. */
class AndroidLSPrivilegeRepository(context: Context) : LSPrivilegeRepository {
    internal companion object {
        const val OffsetsFileName = "offsets.conf"
        const val LegacyOffsetsFileName = "offsets.json"
        const val UserProfilesDirectoryName = "user_profiles"
        const val EditSessionPreferences = "ghostlock_edit_session"
        const val ExtractBinaryName = "libextract.so"
        const val DefaultDebugLocation = "Download/ghostlock-debug-log"
        const val PrefForceAttackTest = "force_attack_test"
        const val PrefDebugExportEnabled = "debug_export_enabled"
        const val PrefDebugExportLocation = "debug_export_location"
        const val PrefDebugKernelLogEnabled = "debug_kernel_log_enabled"
        const val PrefDebugProfileOverrides = "debug_profile_overrides"
        const val PrefSelectedStrategyId = "selected_strategy_id"
        const val PrefLastSucceededStrategyId = "last_succeeded_strategy_id"
        const val PrefLastSucceededRelease = "last_succeeded_release"

        /* Dirty-exit lock scoped to /proc/sys/kernel/random/boot_id. */
        const val DirtyBootFileName = ".ghostlock_dirty_boot.json"
        /** Clean preflight rejection exit code (safe to advance probe queue). */
        const val CleanSkipExitCode = 6
        /** Clean attempt failure exit code (recovered clean; safe to advance probe queue). */
        const val CleanFailureExitCode = 7

        /** Only nonzero exits outside the clean contract lock the boot until reboot. */
        fun recordsDirtyBoot(exitCode: Int): Boolean =
            exitCode != 0 &&
                exitCode != CleanSkipExitCode &&
                exitCode != CleanFailureExitCode

        fun probeOutcomeForExitCode(exitCode: Int): ProbeOutcome = when (exitCode) {
            0 -> ProbeOutcome.Succeeded
            CleanSkipExitCode -> ProbeOutcome.CleanSkip("preflight rejected (exit $exitCode)")
            CleanFailureExitCode -> ProbeOutcome.CleanFailure("clean failure (exit $exitCode)")
            else -> ProbeOutcome.DirtyFailure(exitCode, "exit code $exitCode")
        }

        /* U01-S14: per-run KernelSU log name; the resolved path travels to
         * the native process via LSPRIVILEGE_KSU_LOG. */
        fun ksuLogName(runStamp: Long) = "ghostlock-ksu-$runStamp.log"

        /* Every run's stdout/stderr is redirected here (export or not), so the
         * previous run can be inspected on the next start-up. */
        const val NativeLogFileName = ".ghostlock_native.log"

        /* Attack step status persisted by the app. The native process reports
         * each step on stdout and waits for an ACK on stdin; the app owns the
         * file so a kernel panic still leaves the last in_progress step for the
         * next launch to read. HOCON/JSON. */
        const val RunStateFileName = ".ghostlock_run_state.json"
        const val StatusMarker = "\u001ePRIV_STATUS"
        const val StatusAck = "\u001ePRIV_STATUS_ACK\n"
        const val StatusDisabled = "\u001ePRIV_STATUS_DISABLED"
    }

    private val appContext = context.applicationContext
    private val filesDir: File = appContext.filesDir
    private val preferences get() =
        appContext.getSharedPreferences("ghostlock_prefs", Context.MODE_PRIVATE)
    private val offsetsFile get() = File(filesDir, OffsetsFileName)
    private val builtinProfiles = BuiltinProfileCatalog(appContext)
    private val assetConfigLoader = AssetConfigLoader(appContext)
    private val dirtyWrapArtifactStager = DirtyWrapArtifactStager(appContext)
    private val userProfileStore = UserProfileStore(
        directory = File(filesDir, UserProfilesDirectoryName),
        assetLoader = assetConfigLoader,
    )
    private val profileController = AndroidProfileConfigController(
        appContext,
        filesDir,
        userProfileStore,
        preferences,
    )
    private val cpuPairs = mutableListOf<CpuPair>()
    private val cpuPairLabels = mutableListOf<String>()
    private var selectedCpuPair = 0
    private var safeModeEnabled = false
    private var forceAttackTest = false
    private var shizukuEnabled = false
    /** True once the user flipped the toggle; only then does it override the
     * profile suggestion (PROFILE-SUGGEST-01). */
    private var shizukuPreferenceSet = false
    private var pendingParsedDocument: PendingParsedDocument? = null
    private val shizukuRunner = ShizukuExploitRunner(appContext)

    init {
        buildCpuPairs()
        restoreCpuPair()
        restoreShizukuPreference()
        restoreForceAttackTest()
        dropLegacyOffsetsCache()
        migrateLegacyOffsetsStore()
    }

    /** The old JSON offsets cache is not compatible and is discarded. */
    private fun dropLegacyOffsetsCache() {
        runCatching { File(filesDir, LegacyOffsetsFileName).delete() }
    }

    /**
     * Old builds kept imported offsets and parameter overrides in one HOCON
     * file. Split it: overrides move to preferences, the remaining entries
     * become verbatim user documents, then the legacy file is dropped.
     */
    private fun migrateLegacyOffsetsStore() {
        if (!offsetsFile.isFile) return
        runCatching {
            val entries = parseEntries(offsetsFile.readText()) ?: return@runCatching
            for (raw in entries) {
                val entry = raw.asValueMap() ?: continue
                val release = (entry["release"] as? String).orEmpty()
                if (release.isEmpty()) continue
                val overrides = valueMapOf()
                (entry.remove("execution") as? Map<*, *>)?.let { overrides["execution"] = it }
                (entry.remove("route") as? Map<*, *>)?.let { overrides["route"] = it }
                (entry.remove("fallback") as? Map<*, *>)?.let { overrides["fallback"] = it }
                if (overrides.isNotEmpty()) mergeLegacyOverrides(release, overrides)
                if (entry.size > 1) {
                    userProfileStore.save("$release.conf", HoconSupport.render(entry))
                }
            }
            offsetsFile.delete()
        }.onFailure {
            android.util.Log.e("ZSU-GhostLock", "legacy offsets migration failed", it)
        }
    }

    private fun mergeLegacyOverrides(release: String, overrides: ValueMap) {
        val raw = preferences.getString(PrefDebugProfileOverrides, null)
        val all = runCatching { HoconSupport.parseValue(raw ?: "") }
            .getOrNull().asValueMap() ?: valueMapOf()
        deepMergeValues(all.mutableChild(release), overrides)
        preferences.edit { putString(PrefDebugProfileOverrides, HoconSupport.render(all)) }
    }

    override suspend fun snapshot(): KernelSnapshot {
        val release = GhostlockKernelRelease.current()
        val socName = resolveSocName()
        val facts = currentDeviceFacts(release, socName)
        val evaluated = evaluateStrategies(facts)
        val pinned = selectedStrategyId()
        val queue = StrategyRanker.buildQueue(evaluated, pinned)
        val summaries = evaluated.map { candidate ->
            StrategySummary.fromCandidate(
                candidate = candidate,
                capabilities = BackendRegistry.specFor(candidate.descriptor.backend).capabilities,
            )
        }
        val queueSummaries = queue.map { candidate ->
            StrategySummary.fromCandidate(
                candidate = candidate,
                capabilities = BackendRegistry.specFor(candidate.descriptor.backend).capabilities,
            )
        }
        val dirtyRecord = activeDirtyBootRecord()
        val exactMatch = isKernelSupported()
        val hasGenericMatch = queue.any { it.descriptor.tier != StrategyTier.EXACT_VERIFIED }
        val supportState = when {
            dirtyRecord != null -> SupportState.DIRTY_REBOOT_REQUIRED
            exactMatch -> SupportState.EXACT_MATCH
            hasGenericMatch -> SupportState.GENERIC_AVAILABLE
            else -> SupportState.UNSUPPORTED
        }
        val activeCapabilities = mergeCapabilities(queue)
        /* PROFILE-SUGGEST-01: recommend_shizuku is a suggestion. It seeds the
         * toggle until the user makes an explicit choice, which then overrides
         * it in both directions. */
        val recommendShizuku = release in builtinProfiles.recommendShizuku ||
            importedOffsetsRecommendShizuku(release) ||
            queue.firstOrNull()?.descriptor?.recommendShizuku == true
        val shizukuActive = if (shizukuPreferenceSet) shizukuEnabled else recommendShizuku
        return KernelSnapshot(
            deviceName = resolveDeviceName(),
            kernelRelease = release,
            socName = socName,
            kernelSupported = exactMatch || hasGenericMatch,
            cpuPairs = cpuPairs.toList(),
            cpuPairLabels = cpuPairLabels.toList(),
            selectedCpuPair = selectedCpuPair,
            safeModeEnabled = safeModeEnabled,
            forceAttackTest = forceAttackTest,
            recommendShizuku = recommendShizuku,
            shizukuEnabled = shizukuActive,
            shizukuStatus = if (shizukuActive) shizukuRunner.status()
            else com.zsu.zsu.ghostlock.domain.model.ShizukuStatus.NOT_REQUIRED,
            supportState = supportState,
            strategies = summaries,
            probeQueue = queueSummaries,
            selectedStrategyId = pinned,
            activeCapabilities = activeCapabilities,
            dirtyBootReason = dirtyRecord?.reason?.takeIf { it.isNotBlank() }
                ?: dirtyRecord?.let { "dirty exit (${it.strategyId.ifBlank { release }})" },
        )
    }

    override fun selectedStrategyId(): String? =
        preferences.getString(PrefSelectedStrategyId, null)?.takeIf { it.isNotBlank() }

    override fun selectStrategy(strategyId: String?) {
        preferences.edit {
            if (strategyId.isNullOrBlank()) remove(PrefSelectedStrategyId)
            else putString(PrefSelectedStrategyId, strategyId)
        }
    }

    private fun currentDeviceFacts(release: String, socName: String): DeviceFacts = DeviceFacts(
        unameRelease = release,
        sdkInt = Build.VERSION.SDK_INT,
        securityPatch = Build.VERSION.SECURITY_PATCH.orEmpty(),
        brand = Build.BRAND.orEmpty(),
        socName = socName,
        satisfiedRequirements = EnvironmentProbe.satisfiedRequirements,
    )

    private fun lastSucceededStrategyFor(release: String): String? {
        val savedRelease = preferences.getString(PrefLastSucceededRelease, null)
        if (savedRelease != release) return null
        return preferences.getString(PrefLastSucceededStrategyId, null)?.takeIf { it.isNotBlank() }
    }

    private fun recordSucceededStrategy(release: String, strategyId: String) {
        preferences.edit {
            putString(PrefLastSucceededRelease, release)
            putString(PrefLastSucceededStrategyId, strategyId)
        }
    }

    private fun evaluateStrategies(facts: DeviceFacts): List<StrategyCandidate> {
        val all = buildList {
            addAll(builtinProfiles.strategyDescriptors())
            addAll(userProfileStore.strategyDescriptors())
        }
        return StrategyRanker.evaluateAll(
            descriptors = all,
            facts = facts,
            lastSucceededId = lastSucceededStrategyFor(facts.unameRelease),
        )
    }

    private fun mergeCapabilities(queue: List<StrategyCandidate>): BackendCapabilities {
        if (queue.isEmpty()) return BackendCapabilities.None
        val caps = queue.map { BackendRegistry.specFor(it.descriptor.backend).capabilities }
        return BackendCapabilities(
            needsCpuPair = caps.any { it.needsCpuPair },
            supportsFallbackRoute = caps.any { it.supportsFallbackRoute },
            supportsOfflineImageExtract = caps.any { it.supportsOfflineImageExtract },
            supportsLegacyV1Import = caps.any { it.supportsLegacyV1Import },
            supportsAutoProbe = caps.any { it.supportsAutoProbe },
        )
    }

    private fun dirtyBootFile(): File = File(filesDir, DirtyBootFileName)

    private fun activeDirtyBootRecord(): DirtyBootRecord? {
        val file = dirtyBootFile()
        if (!file.isFile) return null
        val bootId = DirtyBootStateCodec.readCurrentBootId() ?: return null
        val text = runCatching { file.readText(StandardCharsets.UTF_8) }.getOrNull()
        val active = DirtyBootStateCodec.activeForBoot(text, bootId)
        if (active == null) {
            // Boot id changed (device rebooted) or corrupt record: clear automatically.
            runCatching { file.delete() }
        }
        return active
    }

    private fun markDirtyBoot(strategyId: String, reason: String) {
        val bootId = DirtyBootStateCodec.readCurrentBootId() ?: return
        val record = DirtyBootRecord(
            bootId = bootId,
            strategyId = strategyId,
            reason = reason,
            recordedAt = System.currentTimeMillis(),
        )
        runCatching {
            FileOutputStream(dirtyBootFile()).use { out ->
                out.write(DirtyBootStateCodec.encode(record).toByteArray(StandardCharsets.UTF_8))
                out.flush()
                out.fd.sync()
            }
        }
    }

    private fun clearDirtyBoot() {
        runCatching { dirtyBootFile().delete() }
    }

    override fun selectCpuPair(index: Int) {
        if (index !in cpuPairs.indices) return
        selectedCpuPair = index
        appContext.getSharedPreferences("ghostlock_prefs", Context.MODE_PRIVATE).edit {
                putString("cpu_pair", cpuPairs[index].toString())
            }
    }

    override fun setSafeModeEnabled(enabled: Boolean) {
        safeModeEnabled = enabled
    }

    override fun setForceAttackTest(enabled: Boolean) {
        forceAttackTest = enabled
        preferences.edit { putBoolean(PrefForceAttackTest, enabled) }
    }

    override fun setShizukuEnabled(enabled: Boolean) {
        shizukuEnabled = enabled
        shizukuPreferenceSet = true
        appContext.getSharedPreferences("ghostlock_prefs", Context.MODE_PRIVATE)
            .edit {
                putBoolean("shizuku_enabled", enabled)
                putBoolean("shizuku_explicit", true)
            }
        if (enabled) shizukuRunner.requestPermission()
    }

    override fun selectedManagerPackage(): String? =
        preferences.getString(ManagerScanner.PREF_KEY, null)?.takeIf { it.isNotBlank() }

    override fun setSelectedManagerPackage(pkg: String?) {
        preferences.edit { putString(ManagerScanner.PREF_KEY, pkg) }
    }

    override suspend fun installedManagers(): List<ManagerScanner.Candidate> =
        withContext(Dispatchers.IO) {
            runCatching {
                ManagerScanner.scan(appContext.packageManager, appContext.packageName)
            }.getOrDefault(emptyList())
        }

    override fun profileController(): ProfileConfigController = profileController

    /* debug-ui: preferences for the hidden debug screen. */
    override suspend fun debugSettings(): DebugSettings = DebugSettings(
        exportEnabled = preferences.getBoolean(PrefDebugExportEnabled, true),
        exportLocation = normalizeDebugLocation(preferences.getString(PrefDebugExportLocation, null)),
        kernelLogEnabled = preferences.getBoolean(PrefDebugKernelLogEnabled, true),
    )

    override fun setDebugExportEnabled(enabled: Boolean) {
        preferences.edit { putBoolean(PrefDebugExportEnabled, enabled) }
    }

    override fun setDebugExportLocation(location: String) {
        preferences.edit { putString(PrefDebugExportLocation, normalizeDebugLocation(location)) }
    }

    override fun setDebugKernelLogEnabled(enabled: Boolean) {
        preferences.edit { putBoolean(PrefDebugKernelLogEnabled, enabled) }
    }

    private fun normalizeDebugLocation(value: String?): String {
        val cleaned = value.orEmpty().trim().trim('/').replace(Regex("/{2,}"), "/")
        val safe = cleaned.takeIf { candidate ->
            candidate.isNotEmpty() && candidate.split('/').none { it == ".." || it == "." }
        }
        return safe ?: DefaultDebugLocation
    }

    /* Profile configuration now lives in AndroidProfileConfigController: the
     * repository only wires it and forwards the native document. */

    override suspend fun importOffsets(documents: Map<String, String>): OffsetImportResult =
        mergeImported(documents, overwrite = false)

    override suspend fun confirmImport(documents: Map<String, String>): OffsetImportResult =
        mergeImported(documents, overwrite = true)

    private fun mergeImported(documents: Map<String, String>, overwrite: Boolean): OffsetImportResult {
        return try {
            val imported = parseImportDocuments(documents)
                ?: return OffsetImportResult.Failed("not a valid profile document")
            /* Unlike export candidates, imports are never compared against the
             * bundled tables: whatever the user picked lands in the store. */
            val fresh = imported.filter { (it["release"] as? String).orEmpty().isNotEmpty() }
            if (fresh.isEmpty()) return OffsetImportResult.AlreadyPresent

            val releases = freshReleases(fresh)
            val overlaps = releases.filter { userProfileStore.containsRelease(it) }
            if (!overwrite && overlaps.isNotEmpty()) {
                return OffsetImportResult.RequiresOverwrite(overlaps)
            }
            if (overwrite) dropReplacedDocuments(releases)
            for ((name, text) in documents) userProfileStore.save(name, text)
            OffsetImportResult.Imported(releases)
        } catch (error: CancellationException) {
            throw error
        } catch (error: UserProfileStore.MissingIncludes) {
            OffsetImportResult.MissingIncludes(error.files)
        } catch (error: Exception) {
            OffsetImportResult.Failed(error.message ?: "import failed")
        }
    }

    /** Confirmed overwrite: drop old documents fully superseded by [releases]. */
    private fun dropReplacedDocuments(releases: List<String>) {
        val incoming = releases.toSet()
        userProfileStore.list().forEach { stored ->
            if (stored.releases.isNotEmpty() && stored.releases.all { it in incoming }) {
                userProfileStore.delete(stored.name)
            }
        }
    }

    /**
     * Parses every picked document, resolving includes against the picked
     * files first (by full name or base name), then the bundled assets.
     * Anything unresolvable is reported so the user can pick it too; only
     * objects carrying a `release` become entries.
     */
    private fun parseImportDocuments(documents: Map<String, String>): List<ValueMap>? {
        val entries = mutableListOf<ValueMap>()
        documents.forEach { (_, text) ->
            entries += userProfileStore.parseEntries(text, extraDocuments = documents)
        }
        return entries.takeIf { it.isNotEmpty() }
    }

    override suspend fun parseSource(
        input: String,
        xblPath: String?,
        uefiPath: String?,
        vendorBootPath: String?,
        overwrite: Boolean,
        onLog: (String) -> Unit,
    ): ParseResult {
        val parsedFile = File(filesDir, "offsets_parse.tmp")
        var tempBootFile: File? = null
        var tempXblFile: File? = null
        return try {
            if (overwrite) {
                val pending = pendingParsedDocument
                if (pending != null) {
                    pendingParsedDocument = null
                    dropReplacedDocuments(pending.releases)
                    userProfileStore.save(pending.name, pending.text)
                    return ParseResult.Parsed(pending.releases, pending.missing, pending.name)
                }
            }
            val binary = File(appContext.applicationInfo.nativeLibraryDir, ExtractBinaryName)
            if (!binary.isFile) return ParseResult.Failed(1, "missing native binary: ${binary.absolutePath}")

            /* Remote OTA URLs are resolved by the pure-Kotlin extractor so the
             * Android binary ships without the http stack; local files keep
             * going straight to the Rust extractor. */
            val isRemoteUrl = input.startsWith("http://", ignoreCase = true) ||
                input.startsWith("https://", ignoreCase = true)
            val (effectiveInput, effectiveXblPath) = if (isRemoteUrl) {
                val extracted = OtaPayloadExtractor.extractPartitions(
                    url = input,
                    workDir = filesDir,
                    onLog = onLog,
                )
                tempBootFile = extracted.bootFile
                tempXblFile = extracted.xblConfigFile
                Pair(extracted.bootFile.absolutePath, extracted.xblConfigFile?.absolutePath ?: xblPath)
            } else {
                Pair(input, xblPath)
            }

            parsedFile.delete()
            val args = buildList {
                add(effectiveInput)
                if (effectiveXblPath != null) {
                    add("--xbl-config")
                    add(effectiveXblPath)
                }
                if (uefiPath != null) {
                    add("--uefi")
                    add(uefiPath)
                }
                if (vendorBootPath != null) {
                    add("--vendor-boot")
                    add(vendorBootPath)
                }
                /* --format conf: the extractor output is already the flattened
                 * profile (no includes, credential template inlined), so the
                 * stored document needs no legacy conversion. */
                addAll(listOf("--format", "conf", "--out", parsedFile.absolutePath, "--work-dir", filesDir.absolutePath))
            }
            onLog("<k> extract: $effectiveInput")
            val code = runProcess(
                ProcessBuilder(listOf(binary.absolutePath) + args).directory(filesDir).redirectErrorStream(true).apply {
                        environment()["LSPRIVILEGE_HOME"] = filesDir.absolutePath
                        environment()["TMPDIR"] = filesDir.absolutePath
                        environment()["HOME"] = filesDir.absolutePath
                    },
                onLog = onLog,
                timeoutSeconds = 1800,
            )
            onLog("<k> extract exit code=$code")
            if (code != 0 || !parsedFile.isFile) return ParseResult.Failed(code)
            val document = parsedFile.readText()
            val fresh = parseEntries(document) ?: return ParseResult.Failed(code, "invalid extractor output")
            /* Parsed reports are stored as-is, even when they match a bundled
             * profile; loading decides whether they take effect. */
            val filtered = fresh.mapNotNull { it.asValueMap() }
                .filter { (it["release"] as? String).orEmpty().isNotEmpty() }
            if (filtered.isEmpty()) return ParseResult.AlreadyPresent
            val releases = freshReleases(filtered)
            val missing = missingSidecarFields(filtered)
            val overlaps = releases.filter { userProfileStore.containsRelease(it) }
            val name = parsedDocumentName(releases)
            if (!overwrite && overlaps.isNotEmpty()) {
                pendingParsedDocument = PendingParsedDocument(name, document, releases, missing)
                return ParseResult.RequiresOverwrite(overlaps, missing)
            }
            dropReplacedDocuments(releases)
            userProfileStore.save(name, document)
            ParseResult.Parsed(releases, missing, name)
        } catch (error: CancellationException) {
            throw error
        } catch (error: Exception) {
            ParseResult.Failed(1, error.message)
        } finally {
            parsedFile.delete()
            tempBootFile?.delete()
            tempXblFile?.delete()
        }
    }

    override suspend fun runExploit(pair: CpuPair, onLog: (String) -> Unit): Int {
        val lock = GhostlockOperationLock.tryAcquire() ?: run {
            onLog("<s> error: another GhostLock operation is already running")
            return 1
        }
        return lock.use {
            val code = withDebugAttackLog("direct", onLog) { archivedLog, debugDir, writeSidecar ->
                runOrchestratedExploit(pair, useShizuku = false, archivedLog, debugDir, writeSidecar)
            }
            if (code == 0) GhostlockAutoMode.onManualSuccess(appContext)
            code
        }
    }

    override suspend fun runExploitWithShizuku(pair: CpuPair, onLog: (String) -> Unit): Int {
        val lock = GhostlockOperationLock.tryAcquire() ?: run {
            onLog("<s> error: another GhostLock operation is already running")
            return 1
        }
        return lock.use {
            val code = withDebugAttackLog("shizuku", onLog) { archivedLog, debugDir, writeSidecar ->
                runOrchestratedExploit(pair, useShizuku = true, archivedLog, debugDir, writeSidecar)
            }
            if (code == 0) GhostlockAutoMode.onManualSuccess(appContext)
            code
        }
    }

    private suspend fun runOrchestratedExploit(
        pair: CpuPair,
        useShizuku: Boolean,
        archivedLog: (String) -> Unit,
        debugDir: String?,
        writeSidecar: (String, ByteArray) -> Boolean,
    ): Int {
        val release = GhostlockKernelRelease.current()
        activeDirtyBootRecord()?.let { dirty ->
            archivedLog("<s> blocked: previous dirty exit (${dirty.reason}); reboot required")
            return 1
        }
        val facts = currentDeviceFacts(release, resolveSocName())
        val queue = StrategyRanker.buildQueue(evaluateStrategies(facts), selectedStrategyId())
        val hasManualOverride =
            profileController.activeBuiltinRelease() != null || profileController.activeUserProfile() != null
        // Preserve existing single-profile execution whenever a manual builtin/user override is active
        // or no generic multi-strategy queue was resolved.
        if (hasManualOverride || queue.size <= 1) {
            val single = queue.firstOrNull()?.descriptor
            val exitCode = executeSingleAttempt(
                descriptor = single,
                release = release,
                pair = pair,
                useShizuku = useShizuku,
                archivedLog = archivedLog,
                debugDir = debugDir,
                writeSidecar = writeSidecar,
            )
            if (exitCode == 0) {
                clearDirtyBoot()
                if (single != null) recordSucceededStrategy(release, single.id)
            } else if (recordsDirtyBoot(exitCode)) {
                markDirtyBoot(single?.id ?: release, "exit code $exitCode")
            }
            return exitCode
        }

        val session = ProbeOrchestrator.runQueue(
            queue = queue,
            onAttemptStart = { index, total, candidate ->
                archivedLog(
                    "<k> [probe ${index + 1}/$total] ${candidate.descriptor.title} " +
                        "(${candidate.descriptor.backend.token})",
                )
            },
            onAttemptFinished = { index, total, record ->
                when (val outcome = record.outcome) {
                    ProbeOutcome.Succeeded ->
                        archivedLog("<k> [probe ${index + 1}/$total] succeeded")

                    is ProbeOutcome.CleanSkip ->
                        archivedLog("<k> [probe ${index + 1}/$total] skipped cleanly: ${outcome.reason}")

                    is ProbeOutcome.CleanFailure ->
                        archivedLog("<k> [probe ${index + 1}/$total] clean failure: ${outcome.reason}")

                    is ProbeOutcome.DirtyFailure ->
                        archivedLog("<k> [probe ${index + 1}/$total] dirty failure: ${outcome.reason}")
                }
            },
        ) { candidate ->
            probeOutcomeForExitCode(
                executeSingleAttempt(
                    descriptor = candidate.descriptor,
                    release = release,
                    pair = pair,
                    useShizuku = useShizuku,
                    archivedLog = archivedLog,
                    debugDir = debugDir,
                    writeSidecar = writeSidecar,
                ),
            )
        }
        val winner = session.succeeded
        return when {
            winner != null -> {
                clearDirtyBoot()
                recordSucceededStrategy(release, winner.descriptor.id)
                0
            }

            session.abortedDirty -> {
                val last = session.attempts.lastOrNull()
                val reason = (last?.outcome as? ProbeOutcome.DirtyFailure)?.reason ?: "dirty exit"
                markDirtyBoot(last?.candidate?.descriptor?.id ?: release, reason)
                archivedLog("<s> probe chain halted: dirty exit recorded; reboot required")
                session.exitCode
            }

            else -> session.exitCode
        }
    }

    private suspend fun executeSingleAttempt(
        descriptor: StrategyDescriptor?,
        release: String,
        pair: CpuPair,
        useShizuku: Boolean,
        archivedLog: (String) -> Unit,
        debugDir: String?,
        writeSidecar: (String, ByteArray) -> Boolean,
    ): Int {
        val config = if (descriptor != null && descriptor.schemaVersion >= 2) {
            profileController.loadStrategy(descriptor, release, pair)
        } else {
            profileController.load(release, pair)
        }
        val profileBlob = profileController.nativeDocument(config)
        val backendSpec = BackendRegistry.specFor(
            descriptor?.backend ?: com.zsu.zsu.ghostlock.data.component.BackendKind.Cve2026_43499,
        )
        val strategyId = descriptor?.id ?: config.profileId

        if (!useShizuku) {
            return runExploitBinary(
                pair = pair,
                binaryName = "libghostlock.so",
                config = config,
                profileBlob = profileBlob,
                runSteps = backendSpec.runSteps,
                backendKind = backendSpec.kind,
                backendToken = backendSpec.kind.token,
                strategyId = strategyId,
                onLog = archivedLog,
                debugDir = debugDir,
                writeSidecar = writeSidecar,
            )
        }

        archivedLog("<s> resolving profile")
        archivedLog(
            "<s> profile resolved hasProfile=${config.hasProfile} " +
                "blob=${profileBlob?.size ?: 0} invalid=${config.invalidPaths.size}",
        )
        return when {
            !config.hasProfile || profileBlob == null -> {
                archivedLog("<s> error: profile is unavailable for $release")
                CleanSkipExitCode
            }

            config.invalidPaths.isNotEmpty() -> {
                archivedLog(
                    "<s> error: profile has ${config.invalidPaths.size} invalid field(s): " +
                        config.invalidPaths.take(6).joinToString(),
                )
                CleanSkipExitCode
            }

            else -> {
                val runtimeBlob = if (safeModeEnabled) {
                    NativeProfileDocument.patchSafeMode(profileBlob) ?: profileBlob
                } else {
                    profileBlob
                }
                dumpRuntimeProfile(archivedLog, writeSidecar, release, pair, runtimeBlob)
                archivedLog("<b> starting UserService")
                resetRunState(backendSpec.runSteps, backendSpec.kind.token, strategyId)
                shizukuRunner.run(
                    pair, safeModeEnabled,
                    forceAttackTest, profileBlob, debugDir,
                    selectedManagerPackage(), archivedLog,
                ) { step, status ->
                    if (status == "disabled") clearRunState() else applyRunStatus(step, status)
                }
            }
        }
    }

    /* --- attack step status ------------------------------------------------
     * The native process reports each step over stdout and waits for an ACK on
     * stdin. The app persists the status here; a kernel panic leaves the last
     * in_progress step on disk for the next launch to read. */

    private val runStateLock = Any()
    private var runSteps: LinkedHashMap<String, String> = LinkedHashMap()
    private var runBackendToken: String =
        com.zsu.zsu.ghostlock.data.component.BackendKind.Cve2026_43499.token
    private var runStrategyId: String? = null

    private fun persistRunStateLocked() {
        val json = RunStateCodec.encode(
            steps = runSteps,
            updatedAt = System.currentTimeMillis(),
            backend = runBackendToken,
            strategyId = runStrategyId,
        )
        runCatching {
            FileOutputStream(File(filesDir, RunStateFileName)).use { out ->
                out.write(json.toByteArray(StandardCharsets.UTF_8))
                out.flush()
                out.fd.sync()
            }
        }
    }

    private fun resetRunState(
        steps: List<String> = RunStateCodec.Steps,
        backendToken: String = com.zsu.zsu.ghostlock.data.component.BackendKind.Cve2026_43499.token,
        strategyId: String? = null,
    ) = synchronized(runStateLock) {
        runBackendToken = backendToken
        runStrategyId = strategyId
        runSteps = LinkedHashMap<String, String>().apply {
            steps.forEach { put(it, RunStateCodec.NotStarted) }
        }
        persistRunStateLocked()
    }

    private fun applyRunStatus(step: String, status: String) = synchronized(runStateLock) {
        if (!runSteps.containsKey(step)) return@synchronized
        runSteps[step] = status
        persistRunStateLocked()
    }

    private fun clearRunState() = runCatching { File(filesDir, RunStateFileName).delete() }

    /** Handles one stdout line; true when it was a status event, not a log line. */
    private fun handleStatusLine(line: String, process: AtomicReference<Process?>): Boolean {
        if (!line.startsWith(StatusMarker)) return false
        if (line.contains(StatusDisabled)) {
            clearRunState()
            return true
        }
        val parts = line.removePrefix(StatusMarker).trim().split(' ')
        if (parts.size < 2) return true
        applyRunStatus(parts[0], parts[1])
        runCatching {
            process.get()?.outputStream?.apply {
                write(StatusAck.toByteArray(StandardCharsets.UTF_8))
                flush()
            }
        }
        return true
    }

    override suspend fun lastRunStuckStep(): String? = withContext(Dispatchers.IO) {
        runCatching {
            val file = File(filesDir, RunStateFileName)
            if (!file.isFile) return@runCatching null
            RunStateCodec.parseStuckStep(file.readText())
        }.getOrNull()
    }

    private suspend fun withDebugAttackLog(
        entry: String,
        onLog: (String) -> Unit,
        run: suspend ((String) -> Unit, String?, (String, ByteArray) -> Boolean) -> Int,
    ): Int {
        val settings = debugSettings()
        if (!settings.exportEnabled) return run(onLog, null) { _, _ -> false }
        val archive = DebugAttackLog.open(appContext, entry, settings.exportLocation)
        if (archive == null) {
            onLog("<k> warning: cannot create ${settings.exportLocation} debug log")
            return run(onLog, null) { _, _ -> false }
        }
        val archivedLog: (String) -> Unit = { line ->
            runCatching { archive.append(line) }
            onLog(line)
        }
        val writeSidecar: (String, ByteArray) -> Boolean = { name, bytes ->
            runCatching { archive.writeSidecar(name, bytes) }.getOrDefault(false)
        }
        return try {
            /* First line of every archived run log: which app build produced it. */
            archivedLog(
                "<k> ZSU GhostLock ${BuildConfig.VERSION_NAME}+${BuildConfig.VERSION_CODE}",
            )
            archivedLog("<k> debug log: ${archive.folderPath}/${archive.displayName}")
            archivedLog("<k> debug dump dir: ${archive.folderFile.absolutePath}")
            run(
                archivedLog,
                if (settings.kernelLogEnabled) archive.folderFile.absolutePath else null,
                writeSidecar,
            )
        } finally {
            runCatching { archive.close() }
        }
    }

    /**
     * Writes the effective runtime profile into the attempt folder: the resolved
     * HOCON (`profile.conf`) and the exact PRIV1 v2 bytes handed to native
     * (`profile.bin`). No-op when debug export is disabled.
     */
    private fun dumpRuntimeProfile(
        log: (String) -> Unit,
        writeSidecar: (String, ByteArray) -> Boolean,
        release: String,
        pair: CpuPair,
        blob: ByteArray?,
    ) {
        val conf = runCatching { profileController.renderResolvedForDebug(release, pair) }.getOrNull()
        val confWritten = conf?.let {
            writeSidecar("profile.conf", it.toByteArray(StandardCharsets.UTF_8))
        } ?: false
        val blobWritten = blob?.let { writeSidecar("profile.bin", it) } ?: false
        if (confWritten || blobWritten) {
            log("<k> runtime profile written: profile.conf/profile.bin")
        }
    }

    override fun requestShizukuPermission() = shizukuRunner.requestPermission()

    override fun setShizukuStatusListener(listener: (() -> Unit)?) =
        shizukuRunner.setStatusListener(listener)

    private suspend fun runExploitBinary(
        pair: CpuPair,
        binaryName: String,
        config: ProfileConfig,
        profileBlob: ByteArray?,
        runSteps: List<String>,
        backendKind: BackendKind,
        backendToken: String,
        strategyId: String,
        onLog: (String) -> Unit,
        debugDir: String?,
        writeSidecar: (String, ByteArray) -> Boolean,
    ): Int {
        val workDir = filesDir
        return try {
            val binary = File(appContext.applicationInfo.nativeLibraryDir, binaryName)
            require(binary.isFile) { "missing native binary: ${binary.absolutePath}" }
            val ksud = resolveKsudPath(onLog)
            val isApatch = ManagerScanner.isApatch(ksud)
            val daemonTag = if (isApatch) "[apd]" else "[ksu]"
            if (ksud != null) {
                onLog("<k> ${if (isApatch) "apd" else "ksud"} ready: ${ksud.absolutePath}")
            } else {
                onLog("<k> warning: ksud/apd not found")
            }
            // U01-S14: a per-run KernelSU log path so a previous run's markers
            // can never satisfy the handoff probe; passed to the native process.
            val ksuLog = File(workDir, ksuLogName(System.currentTimeMillis()))
            val nativeLog = File(workDir, NativeLogFileName)
            nativeLog.writeText("")
            val release = GhostlockKernelRelease.current()
            onLog(
                "<k> profile: hasProfile=${config.hasProfile} " +
                    "invalid=${config.invalidPaths.size} release=$release backend=$backendToken",
            )
            if (!config.hasProfile) {
                error(
                    "no profile matched $release; import its .conf and select it, " +
                        "or pick a built-in release",
                )
            }
            if (config.invalidPaths.isNotEmpty()) {
                error(
                    "profile has ${config.invalidPaths.size} invalid field(s): " +
                        config.invalidPaths.take(6).joinToString(),
                )
            }
            var resolvedBlob = profileBlob
                ?: error("profile is unavailable for $release")
            // v2: safe_mode lives in the meta section; there is no fixed slot
            // offset, so the blob is rescanned and rewritten.
            if (safeModeEnabled) {
                resolvedBlob = NativeProfileDocument.patchSafeMode(resolvedBlob) ?: resolvedBlob
            }
            dumpRuntimeProfile(onLog, writeSidecar, release, pair, resolvedBlob)
            try {
                if (dirtyWrapArtifactStager.stageIfNeeded(workDir, backendKind, resolvedBlob)) {
                    onLog("<k> DirtyWrap artifacts staged in ${workDir.absolutePath}")
                }
            } catch (error: DirtyWrapArtifactException) {
                onLog("<s> error: ${error.message}")
                return CleanSkipExitCode
            }
            val ksuOffset = AtomicLong()
            val nativeOffset = AtomicLong()
            val processRef = AtomicReference<Process?>(null)
            // tag root-script lines so they cannot be read as the native stages'
            val ksuSink: (String) -> Unit = { onLog("$daemonTag $it") }
            // status events are consumed here (persisted + ACKed); plain lines are logs
            val nativeSink: (String) -> Unit = { line ->
                if (!handleStatusLine(line, processRef)) onLog(line)
            }
            val tailer = Thread {
                try {
                    while (!Thread.currentThread().isInterrupted) {
                        tailKsuLog(nativeLog, nativeOffset, nativeSink)
                        tailKsuLog(ksuLog, ksuOffset, ksuSink)
                        Thread.sleep(200)
                    }
                } catch (_: InterruptedException) {
                    Thread.currentThread().interrupt()
                }
            }.apply {
                name = "ksu-log-tailer"
                isDaemon = true
                start()
            }
            val argv = mutableListOf(
                binary.absolutePath,
                "--lsprivilege-app-call",
                "--enable-status-record",
            )
            if (forceAttackTest) {
                argv += "--force-attack"
            }
            if (!debugDir.isNullOrEmpty()) {
                argv += listOf("--dump-kernel-log", debugDir)
            }
            val command = ProcessBuilder(argv)
                .directory(workDir)
                .redirectErrorStream(true)
                .redirectOutput(nativeLog)
                .apply {
                    environment()["LSPRIVILEGE_HOME"] = workDir.absolutePath
                    environment()["TMPDIR"] = workDir.absolutePath
                    environment()["HOME"] = workDir.absolutePath
                    environment()["LSPRIVILEGE_KSU_LOG"] = ksuLog.absolutePath
                    if (ksud != null) environment()["LSPRIVILEGE_KSUD"] = ksud.absolutePath
                }
            onLog("<b> starting native: ${binary.absolutePath}")
            resetRunState(runSteps, backendToken, strategyId)
            try {
                val nativeCode = runProcess(
                    command,
                    onLog = {},
                    captureOutput = false,
                    stdin = resolvedBlob,
                    frameStdin = true,
                    onProcess = { processRef.set(it) },
                )
                onLog("<b> native exited code=$nativeCode")
                nativeCode
            } finally {
                withContext(Dispatchers.IO) {
                    tailer.interrupt()
                    tailer.join(1000)
                    tailKsuLog(nativeLog, nativeOffset, onLog)
                    tailKsuLog(ksuLog, ksuOffset, ksuSink)
                }
            }
        } catch (error: CancellationException) {
            throw error
        } catch (error: Exception) {
            onLog("<-> error: ${error::class.simpleName}: ${error.message}")
            1
        }
    }

    override suspend fun readDocument(uri: String): String =
        appContext.contentResolver.openInputStream(uri.toUri())?.bufferedReader()?.use { it.readText() } ?: throw IOException("cannot open $uri")

    override suspend fun cacheDocument(uri: String, fileName: String): String {
        val target = File(filesDir, fileName)
        appContext.contentResolver.openInputStream(uri.toUri())?.use { input ->
            target.outputStream().use(input::copyTo)
        } ?: throw IOException("cannot open $uri")
        return target.absolutePath
    }

    override suspend fun userProfiles(): List<UserProfileFile> =
        withContext(Dispatchers.IO) {
            userProfileStore.list().map { stored ->
                UserProfileFile(
                    name = stored.name,
                    releases = stored.releases,
                    importedAt = stored.importedAt,
                    sizeBytes = stored.sizeBytes,
                    parseError = stored.parseError,
                    version = stored.version,
                )
            }
        }

    override suspend fun deleteUserProfile(name: String): Boolean {
        val deleted = withContext(Dispatchers.IO) { userProfileStore.delete(name) }
        if (deleted) profileController.onUserProfileDeleted(name)
        return deleted
    }

    override suspend fun renameUserProfile(name: String, newName: String): String? {
        val renamed = withContext(Dispatchers.IO) { userProfileStore.rename(name, newName) }
        if (renamed != null) profileController.onUserProfileRenamed(name, renamed)
        return renamed
    }

    /** Renders a stored document as HOCON and shares it; returns the URI. */
    override suspend fun exportUserProfile(name: String): String {
        val hocon = withContext(Dispatchers.IO) { userProfileStore.exportHocon(name) }
            ?: throw IOException("cannot export $name")
        return publishOffsets(OffsetCandidate(name.substringBeforeLast('.'), hocon))
    }

    /**
     * Converts a stored legacy document into the current layout and stores the
     * result as a new user document; returns its name, or null on failure.
     */
    override suspend fun convertUserProfile(name: String): String? {
        val hocon = withContext(Dispatchers.IO) { userProfileStore.exportHocon(name) }
            ?: return null
        val base = name.substringBeforeLast('.')
        return withContext(Dispatchers.IO) {
            userProfileStore.save("$base-converted.conf", hocon)
        }
    }

    /* ---- editing session: isolated from the live attack controller ---- */

    private var editSession: AndroidProfileConfigController? = null
    private var editSessionTargetName: String? = null
    private var editSessionTargetRelease: String? = null
    private var editSessionLive = false

    override suspend fun beginEditSession(name: String?): ProfileConfig? =
        withContext(Dispatchers.IO) {
            endEditSession()
            val deviceRelease = GhostlockKernelRelease.current()
            val pair = cpuPairs.getOrNull(selectedCpuPair) ?: return@withContext null
            /* A stored document is edited against its own release: the device
             * release would resolve the bundled profile instead and hide the
             * imported geometry. Only the live controller stays device-keyed. */
            val targetRelease = name?.let { userProfileStore.releasesOf(it).firstOrNull() }
                ?: deviceRelease
            val sessionPreferences = appContext.getSharedPreferences(
                EditSessionPreferences,
                Context.MODE_PRIVATE,
            )
            sessionPreferences.edit { clear() }
            editSessionLive = name != null && name == profileController.activeUserProfile()
            if (editSessionLive) {
                val overrides = profileController.overridesSnapshot(deviceRelease)
                if (overrides.isNotEmpty()) {
                    /* The store keeps one entry per release, so wrap it back. */
                    sessionPreferences.edit(commit = true) {
                        putString(
                            AndroidProfileConfigController.PrefDebugProfileOverrides,
                            HoconSupport.render(valueMapOf(deviceRelease to overrides)),
                        )
                    }
                }
            }
            val session = AndroidProfileConfigController(
                context = appContext,
                filesDir = filesDir,
                userProfiles = userProfileStore,
                preferences = sessionPreferences,
                forcedUserProfile = name,
                forcedBuiltinRelease = profileController.activeBuiltinRelease(),
            )
            editSession = session
            editSessionTargetName = name
            editSessionTargetRelease = targetRelease
            runCatching { session.load(targetRelease, pair) }.getOrNull()
        }

    override fun editSessionController(): ProfileConfigController? = editSession

    override fun editSessionIsLive(): Boolean = editSessionLive

    override fun editSessionTarget(): String? = editSessionTargetName

    override fun editSessionRelease(): String? = editSessionTargetRelease

    override suspend fun saveEditSessionInPlace(): Boolean = withContext(Dispatchers.IO) {
        if (editSessionLive) return@withContext false
        val session = editSession ?: return@withContext false
        val target = editSessionTargetName ?: return@withContext false
        val release = editSessionTargetRelease
            ?: GhostlockKernelRelease.current()
        val pair = cpuPairs.getOrNull(selectedCpuPair) ?: return@withContext false
        val document = session.renderResolved(release, pair) ?: return@withContext false
        userProfileStore.overwrite(target, document)
    }

    override suspend fun commitEditSession(): Boolean = withContext(Dispatchers.IO) {
        if (!editSessionLive) return@withContext false
        val session = editSession ?: return@withContext false
        val release = GhostlockKernelRelease.current()
        profileController.replaceOverrides(release, session.overridesSnapshot(release))
        val pair = cpuPairs.getOrNull(selectedCpuPair) ?: return@withContext false
        runCatching { profileController.load(release, pair) }.isSuccess
    }

    override suspend fun saveEditSessionAsNew(): String? = withContext(Dispatchers.IO) {
        val session = editSession ?: return@withContext null
        val release = editSessionTargetRelease
            ?: GhostlockKernelRelease.current()
        val pair = cpuPairs.getOrNull(selectedCpuPair) ?: return@withContext null
        val stem = (editSessionTargetName ?: release)
            .substringBeforeLast('.')
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
        val name = "${stem.ifEmpty { "profile" }}-edited.conf"
        if (session.saveResolved(release, pair, name)) name else null
    }

    override suspend fun exportEditSession(): String = withContext(Dispatchers.IO) {
        val session = editSession ?: throw IOException("no editing session")
        val release = editSessionTargetRelease
            ?: GhostlockKernelRelease.current()
        val pair = cpuPairs.getOrNull(selectedCpuPair) ?: throw IOException("no cpu pair")
        val document = session.renderResolved(release, pair)
            ?: throw IOException("cannot render the edited profile")
        val stem = editSessionTargetName?.substringBeforeLast('.') ?: release
        publishOffsets(OffsetCandidate(stem.ifEmpty { release }, document))
    }

    override fun endEditSession() {
        editSession = null
        editSessionTargetName = null
        editSessionTargetRelease = null
        editSessionLive = false
    }

    override suspend fun publishOffsets(candidate: OffsetCandidate): String {
        val safeRelease = candidate.release.replace(Regex("[^A-Za-z0-9._-]"), "_")
        val values = ContentValues().apply {
            put(MediaStore.Downloads.DISPLAY_NAME, "offsets-$safeRelease.conf")
            put(MediaStore.Downloads.MIME_TYPE, "text/plain")
        }
        val uri = appContext.contentResolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values) ?: throw IOException("cannot create download entry")
        appContext.contentResolver.openOutputStream(uri)?.use { output ->
            output.write(candidate.document.toByteArray(StandardCharsets.UTF_8))
        } ?: throw IOException("cannot open download entry")
        return uri.toString()
    }

    override fun close() {
        shizukuRunner.close()
        synchronized(processes) {
            processes.forEach(Process::destroyForcibly)
            processes.clear()
        }
    }

    /**
     * Legacy/parse helper: reads HOCON or JSON text into a list of entries.
     * Stored user documents are parsed by [UserProfileStore] instead.
     */
    private fun parseEntries(text: String): ValueList? {
        if (text.isBlank()) return null
        return try {
            when (val value = HoconSupport.parseValue(text)) {
                is List<*> -> value.asValueList()
                is Map<*, *> -> ValueList().apply { value.asValueMap()?.let(::add) }
                else -> null
            }
        } catch (_: Exception) {
            null
        }
    }

    private class PendingParsedDocument(
        val name: String,
        val text: String,
        val releases: List<String>,
        val missing: Set<String>,
    )

    /**
     * Fields a parsed profile still lacks that only an xbl_config FDT or uefi
     * memory map can fill. Used to prompt for the optional sidecars.
     */
    private fun missingSidecarFields(entries: List<ValueMap>): Set<String> =
        if (entries.isNotEmpty() && entries.all { it.getLongAt("kernel_phys_load") == null }) {
            setOf("kernel_phys_load")
        } else {
            emptySet()
        }

    private fun parsedDocumentName(releases: List<String>): String {
        val stem = releases.firstOrNull().orEmpty()
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .ifEmpty { "parsed" }
        return "$stem.conf"
    }

    private fun freshReleases(entries: List<*>): List<String> =
        entries.mapNotNull { (it.asValueMap()?.get("release") as? String) }.distinct()

    private fun isKernelSupported(): Boolean {
        val version = GhostlockKernelRelease.current()
        return version in builtinProfiles.unames || importedOffsetsMatch(version)
    }

    private fun importedOffsetsMatch(version: String): Boolean =
        userProfileStore.containsRelease(version)

    private fun importedOffsetsRecommendShizuku(version: String): Boolean =
        userProfileStore.recommendsShizuku(version)

    private fun buildCpuPairs() {
        cpuPairs.clear()
        cpuPairLabels.clear()
        val online = parseCpuList(readSysFile("/sys/devices/system/cpu/online"))
        online.groupBy { readMaxFreq(it) }.filterKeys { it > 0 }.toSortedMap(compareByDescending { it }).forEach { (freq, cluster) ->
                cluster.sorted().chunked(2).filter { it.size == 2 }.forEach { pair ->
                    cpuPairs += CpuPair(pair[0], pair[1])
                    cpuPairLabels += "${pair[0]},${pair[1]} · ${formatFreq(freq)}"
                }
            }
        if (CpuPair(0, 1) !in cpuPairs) {
            cpuPairs += CpuPair(0, 1)
            val freq = readMaxFreq(0)
            cpuPairLabels += "0,1" + if (freq > 0) " · ${formatFreq(freq)}" else ""
        }
    }

    private fun restoreCpuPair() {
        val saved = appContext.getSharedPreferences("ghostlock_prefs", Context.MODE_PRIVATE).getString("cpu_pair", null) ?: return
        val pair = saved.split(',').mapNotNull { it.trim().toIntOrNull() }
        if (pair.size == 2) cpuPairs.indexOf(CpuPair(pair[0], pair[1])).takeIf { it >= 0 }?.let { selectedCpuPair = it }
    }

    private fun restoreShizukuPreference() {
        val prefs = appContext.getSharedPreferences("ghostlock_prefs", Context.MODE_PRIVATE)
        shizukuPreferenceSet = prefs.getBoolean("shizuku_explicit", false)
        shizukuEnabled = prefs.getBoolean("shizuku_enabled", false)
    }

    private fun restoreForceAttackTest() {
        forceAttackTest = preferences.getBoolean(PrefForceAttackTest, false)
    }

    private fun parseCpuList(value: String): List<Int> = value.split(',').flatMap { part ->
        val range = part.trim().split('-').mapNotNull { it.toIntOrNull() }
        when (range.size) {
            1 -> range
            2 -> (range[0]..range[1]).toList()
            else -> emptyList()
        }
    }

    private fun readMaxFreq(cpu: Int): Long = readSysFile("/sys/devices/system/cpu/cpu$cpu/cpufreq/cpuinfo_max_freq").toLongOrNull() ?: -1L

    private fun formatFreq(khz: Long): String =
        if (khz >= 1_000_000L) "%.2f GHz".format(Locale.ROOT, khz / 1_000_000.0) else "%.0f MHz".format(Locale.ROOT, khz / 1000.0)

    private fun readSysFile(path: String): String = File(path).takeIf { it.isFile }?.useLines { it.firstOrNull()?.trim().orEmpty() } ?: ""

    @SuppressLint("PrivateApi")
    private fun systemProperty(key: String): String = try {
        val properties = Class.forName("android.os.SystemProperties")
        properties.getMethod("get", String::class.java).invoke(null, key) as? String ?: ""
    } catch (_: Throwable) {
        ""
    }

    private fun validDeviceName(value: String?): String? =
        value?.trim()?.takeIf { it.isNotEmpty() && !it.contains("unknown", true) && !it.contains("null", true) }

    private fun resolveDeviceName(): String {
        val manufacturer = Build.MANUFACTURER.orEmpty()
        val marketName = when (manufacturer.lowercase(Locale.ROOT)) {
            "xiaomi" -> firstValidProperty("ro.product.marketname")
            "oppo", "oneplus", "realme", "oplus" -> {
                val cn = Locale.getDefault().country.equals("CN", true)
                firstValidProperty(
                    *(if (cn) arrayOf(
                        "ro.vendor.oplus.market.name", "ro.vendor.oplus.market.enname"
                    ) else arrayOf("ro.vendor.oplus.market.enname", "ro.vendor.oplus.market.name"))
                )
            }

            "vivo" -> firstValidProperty("ro.vivo.market.name")
            "honor", "huawei" -> firstValidProperty("ro.config.marketing_name")
            "zte", "nubia" -> firstValidProperty("ro.vendor.product.ztename")
            else -> null
        }
        return marketName ?: listOfNotNull(
            manufacturer, Build.BRAND.orEmpty().takeIf { !it.equals(manufacturer, true) }, Build.MODEL.orEmpty()
        ).filter { it.isNotBlank() }.joinToString(" ")
    }

    private fun resolveSocName(): String = listOf(
        systemProperty("ro.soc.manufacturer"),
        systemProperty("ro.soc.model"),
    ).mapNotNull(::validDeviceName).joinToString(" ").ifBlank { "unknown" }

    private fun firstValidProperty(vararg keys: String): String? = keys.asSequence().firstNotNullOfOrNull { validDeviceName(systemProperty(it)) }

    /** First manager daemon binary (libksud.so / libapd.so) in resolvePackages order, or null. */
    private fun resolveKsudPath(onLog: (String) -> Unit): File? =
        ManagerScanner.resolveDaemonBinary(appContext.packageManager, selectedManagerPackage())
            ?: run {
                onLog("<k> no manager app with libksud.so / libapd.so found")
                null
            }

    private suspend fun runProcess(
        builder: ProcessBuilder,
        onLog: (String) -> Unit = {},
        timeoutSeconds: Long = 300,
        captureOutput: Boolean = true,
        stdin: ByteArray? = null,
        frameStdin: Boolean = false,
        onProcess: ((Process) -> Unit)? = null,
    ): Int = runInterruptible {
        val process = builder.start()
        synchronized(processes) { processes += process }
        if (stdin != null) {
            if (frameStdin) {
                /* 4-byte big-endian length + payload, stdin kept open for the
                 * status-record ACK channel. */
                runCatching {
                    val out = process.outputStream
                    val length = stdin.size
                    out.write(
                        byteArrayOf(
                            (length ushr 24).toByte(),
                            (length ushr 16).toByte(),
                            (length ushr 8).toByte(),
                            length.toByte(),
                        ),
                    )
                    out.write(stdin)
                    out.flush()
                }
            } else {
                runCatching { process.outputStream.use { it.write(stdin) } }
            }
        }
        onProcess?.invoke(process)
        val reader = if (captureOutput) Thread {
            try {
                process.inputStream.bufferedReader(StandardCharsets.UTF_8).useLines { lines -> lines.forEach(onLog) }
            } catch (_: IOException) {
            }
        }.apply {
            name = "process-output-reader"
            isDaemon = true
        } else null
        try {
            reader?.start()
            val finished = process.waitFor(timeoutSeconds, TimeUnit.SECONDS)
            if (!finished) {
                process.destroy()
                if (!process.waitFor(5, TimeUnit.SECONDS)) process.destroyForcibly()
            }
            reader?.let(::joinReader)
            if (finished) process.exitValue() else -1
        } finally {
            if (process.isAlive) process.destroyForcibly()
            reader?.interrupt()
            runCatching { process.inputStream.close() }
            reader?.let(::joinReader)
            synchronized(processes) { processes -= process }
        }
    }

    private fun joinReader(reader: Thread) {
        try {
            reader.join(3000)
        } catch (_: InterruptedException) {
            Thread.currentThread().interrupt()
        }
    }

    private fun tailKsuLog(logFile: File, offset: AtomicLong, onLog: (String) -> Unit) {
        if (!logFile.isFile) return
        synchronized(offset) {
            runCatching {
                RandomAccessFile(logFile, "r").use { file ->
                    val position = offset.get().takeIf { it <= file.length() } ?: 0L
                    file.seek(position)
                    var lastComplete = position
                    val pending = StringBuilder()
                    while (true) {
                        val byte = file.read()
                        if (byte == -1) break
                        if (byte == '\n'.code) {
                            if (pending.isNotEmpty()) onLog(pending.toString())
                            pending.clear()
                            lastComplete = file.filePointer
                        } else {
                            pending.append(byte.toChar())
                        }
                    }
                    offset.set(lastComplete)
                }
            }
        }
    }

    private val processes = mutableSetOf<Process>()

}
