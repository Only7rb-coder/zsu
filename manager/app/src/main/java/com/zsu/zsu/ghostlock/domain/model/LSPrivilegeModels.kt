package com.zsu.zsu.ghostlock.domain.model

import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.FrontendKind
import com.zsu.zsu.ghostlock.data.profile.BackendCapabilities
import com.zsu.zsu.ghostlock.data.profile.Cve2026_43499Spec
import com.zsu.zsu.ghostlock.data.profile.StrategyCandidate
import com.zsu.zsu.ghostlock.data.profile.StrategySource
import com.zsu.zsu.ghostlock.data.profile.StrategyTier

/** Four-state device support summary for the Home status card. */
enum class SupportState {
    /** Matched an exact uname -r verified profile. */
    EXACT_MATCH,

    /** No exact profile, but one or more generic probe strategies matched. */
    GENERIC_AVAILABLE,

    /** Previous attempt during this boot exited dirty; reboot required before retrying. */
    DIRTY_REBOOT_REQUIRED,

    /** Neither exact nor generic strategies matched this device. */
    UNSUPPORTED,
}

/** Typed leaf value for the profile tree editor (numbers, booleans, enums, text). */
sealed interface FieldValue {
    data class IntVal(val value: Long) : FieldValue
    data class BoolVal(val value: Boolean) : FieldValue
    data class EnumVal(val value: String, val options: List<String>) : FieldValue
    data class TextVal(val value: String) : FieldValue
    data object Unset : FieldValue
}

/** UI-facing summary of one evaluated exploit strategy. */
data class StrategySummary(
    val id: String,
    val title: String,
    val backend: String,
    val frontend: String,
    val route: String?,
    val tier: StrategyTier,
    val source: StrategySource,
    val matched: Boolean,
    val runnable: Boolean,
    val matchReason: String,
    val lastSucceeded: Boolean,
    val autoProbe: Boolean,
    val capabilities: BackendCapabilities,
) {
    companion object {
        fun fromCandidate(candidate: StrategyCandidate, capabilities: BackendCapabilities): StrategySummary =
            StrategySummary(
                id = candidate.descriptor.id,
                title = candidate.descriptor.title,
                backend = candidate.descriptor.backend.token,
                frontend = candidate.descriptor.frontend.token,
                route = candidate.descriptor.route?.token,
                tier = candidate.descriptor.tier,
                source = candidate.descriptor.source,
                matched = candidate.isMatched,
                runnable = candidate.isRunnable,
                matchReason = candidate.matchReason,
                lastSucceeded = candidate.lastSucceeded,
                autoProbe = candidate.descriptor.autoProbe,
                capabilities = capabilities,
            )
    }
}

data class CpuPair(val primary: Int, val consumer: Int) {
    override fun toString(): String = "$primary,$consumer"
}

data class KernelSnapshot(
    val deviceName: String,
    val kernelRelease: String,
    val socName: String = "",
    val kernelSupported: Boolean,
    val cpuPairs: List<CpuPair>,
    val cpuPairLabels: List<String>,
    val selectedCpuPair: Int,
    val safeModeEnabled: Boolean,
    /** Skip the pre-attack KernelSU check and run the exploit as a test. */
    val forceAttackTest: Boolean = false,
    /** Profile/imported offsets force the Shizuku path. */
    val recommendShizuku: Boolean,
    /** User-selected Shizuku path for kernels that do not require it. */
    val shizukuEnabled: Boolean = false,
    val shizukuStatus: ShizukuStatus,
    val supportState: SupportState = if (kernelSupported) SupportState.EXACT_MATCH else SupportState.UNSUPPORTED,
    /** All evaluated strategies for this device (matched + unmatched for diagnostics). */
    val strategies: List<StrategySummary> = emptyList(),
    /** Effective execution queue (single item when locked, ranked list when auto). */
    val probeQueue: List<StrategySummary> = emptyList(),
    /** Explicitly locked strategy id, or null for automatic probe queue. */
    val selectedStrategyId: String? = null,
    /** Merged UI capability flags for the active strategy or probe queue. */
    val activeCapabilities: BackendCapabilities = BackendCapabilities.None,
    /** Non-null when a dirty exit was recorded during the current boot_id. */
    val dirtyBootReason: String? = null,
)

enum class ShizukuStatus { NOT_REQUIRED, NOT_RUNNING, PERMISSION_REQUIRED, READY }

enum class LogTone { Default, Error, Success, Warning, Progress, Kotlin, Shizuku }

data class LogEntry(val text: String, val tone: LogTone)

data class OffsetCandidate(val release: String, val document: String)

/** One verbatim user-imported document in the user profile folder. */
data class UserProfileFile(
    val name: String,
    val releases: List<String>,
    val importedAt: Long,
    val sizeBytes: Long,
    val parseError: Boolean,
    /** 1 = legacy layout (load only), 2 = current layout (editable). */
    val version: Int = 2,
)

/** One editable advisory execution value (PROFILE-SUGGEST-01 / profile-ui). */
data class ExecutionFieldValue(
    val path: String,
    val value: Long,
    val overridden: Boolean,
)

/** Debug-only export preferences shown by the hidden debug screen. */
data class DebugSettings(
    val exportEnabled: Boolean = true,
    val exportLocation: String = "Download/ghostlock-debug-log",
    val kernelLogEnabled: Boolean = true,
)

/** One node of the resolved profile tree: a group or a typed leaf. */
data class ProfileFieldNode(
    val path: String,
    val name: String,
    val value: Long? = null,
    /** True when this field or any descendant has an explicit override. */
    val overridden: Boolean = false,
    val children: List<ProfileFieldNode> = emptyList(),
    val typedValue: FieldValue = value?.let { FieldValue.IntVal(it) } ?: FieldValue.Unset,
) {
    val isGroup: Boolean get() = children.isNotEmpty()
}

/** Resolved execution view for the advanced editor (controller-owned). */
data class ProfileConfig(
    val release: String,
    val hasProfile: Boolean,
    /** Hierarchical view of every leaf field, override flags included. */
    val roots: List<ProfileFieldNode> = emptyList(),
    /** General (execution tuning) subset exposed by the parameters screen. */
    val general: List<ExecutionFieldValue> = emptyList(),
    /** Explicit route from the profile; null means geometry inference or route-less backend. */
    val route: String? = null,
    /** Declared fallback route ("none"/"<route>"); null means unset. */
    val fallbackTo: String? = null,
    /** Dotted paths whose resolved value violates the profile rules. */
    val invalidPaths: Set<String> = emptySet(),
    /** Stable profile/strategy identifier (equals `release` for v1 exact profiles). */
    val profileId: String = release,
    val schemaVersion: Int = 1,
    val backend: String = BackendKind.Cve2026_43499.token,
    val frontend: String = FrontendKind.RootChild.token,
    val allowedRoutes: List<String> = Routes,
    val capabilities: BackendCapabilities = Cve2026_43499Spec.capabilities,
) {
    companion object {
        /** Routes a profile may declare ("" is the inference fallback). */
        val Routes = listOf("tcp_zerocopy", "select_stack", "multicast_waiter")

        /**
         * Route-independent execution tuning paths the general editor always
         * exposes. Route-specific tuning is appended dynamically from the
         * resolved profile for the active route (plus its fallback), so a
         * profile never shows another route's knobs.
         */
        val GeneralPaths = listOf(
            "execution.selected_cpus.main",
            "execution.selected_cpus.consumer",
            "execution.heap.prepare_max_attempts",
            "execution.heap.prepare_timeout_ms",
            "execution.heap.kernelsnitch_timeout_ms",
            "execution.race.route_wait_ms",
            "execution.race.route_done_timeout_ms",
            "execution.race.setup_settle_us",
            "execution.race.state_poll_interval_us",
            "execution.stages.w1_attempts",
            "execution.stages.w1_settle_us",
            "execution.stages.w1_scratch_repair_attempts",
            "execution.stages.w2_attempts",
            "execution.stages.w2_settle_us",
            "execution.stages.w3_chain_rounds",
            "execution.stages.w3_attempts",
            "execution.stages.w3_settle_us",
            "execution.handoff.pre_dispatch_settle_ms",
            "execution.handoff.module_poll_attempts",
            "execution.handoff.module_poll_interval_ms",
            "execution.handoff.enforce_poll_attempts",
            "execution.handoff.enforce_poll_interval_ms",
        )
    }
}

data class KernelOffsets(
    val release: String,
    val scalars: Map<String, Long?>,
    val symbols: Map<String, Long?>,
    val structFields: Map<String, Long?>,
)

sealed interface OffsetImportResult {
    data class Imported(val releases: List<String>) : OffsetImportResult
    data class RequiresOverwrite(val releases: List<String>) : OffsetImportResult
    data object AlreadyPresent : OffsetImportResult
    data class MissingIncludes(val files: List<String>) : OffsetImportResult
    data class Failed(val reason: String) : OffsetImportResult
}

sealed interface ParseResult {
    /** Fields only an xbl_config/uefi sidecar can supply (e.g.
     * `kernel_phys_load`) that the parsed profile is still missing. */
    data class Parsed(
        val releases: List<String>,
        val missing: Set<String> = emptySet(),
        /** Name of the stored document, so the caller can auto-load it. */
        val documentName: String? = null,
    ) : ParseResult

    data class RequiresOverwrite(
        val releases: List<String>,
        val missing: Set<String> = emptySet(),
    ) : ParseResult

    data object AlreadyPresent : ParseResult

    data class Failed(val code: Int, val reason: String? = null) : ParseResult
}
