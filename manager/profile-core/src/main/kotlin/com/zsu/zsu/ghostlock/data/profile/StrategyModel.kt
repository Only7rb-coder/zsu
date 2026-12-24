package com.zsu.zsu.ghostlock.data.profile

import com.zsu.zsu.ghostlock.data.ValueMap
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.ComponentAvailability
import com.zsu.zsu.ghostlock.data.component.FrontendKind
import com.zsu.zsu.ghostlock.data.route.RouteKind

enum class StrategyTier(val token: String, val sortRank: Int) {
    EXACT_VERIFIED("exact_verified", 300),
    GENERIC("generic", 200),
    EXPERIMENTAL("experimental", 100),
    ;

    companion object {
        fun fromToken(token: String?): StrategyTier? = entries.firstOrNull { it.token == token }
    }
}

enum class StrategySource(val sortRank: Int) {
    USER_IMPORTED(30),
    BUILTIN_EXACT(20),
    BUILTIN_GENERIC(10),
}

/**
 * Prerequisites a schema v2 strategy declares in its top-level `requires`
 * list. Each token maps to one bit reported by the one-time startup
 * environment probe; matching rejects candidates missing a required bit.
 */
enum class StrategyRequirement(val token: String, val bit: ULong) {
    KTLS_ENABLED("ktls_enabled", 1uL),
    ;

    fun isSatisfiedBy(facts: DeviceFacts): Boolean =
        (facts.satisfiedRequirements and bit) != 0uL

    companion object {
        fun fromToken(token: String?): StrategyRequirement? = entries.firstOrNull { it.token == token }
    }
}

sealed interface MatchOutcome {
    data class Matched(val reason: String) : MatchOutcome
    data class Rejected(val reason: String) : MatchOutcome
}

/** One per-KMI kernel version range; omitted bounds are unbounded and inclusive. */
data class KernelRange(
    val kmi: String,
    val min: String? = null,
    val max: String? = null,
)

private data class ParsedKernelRange(
    val kmi: String,
    val min: KernelVersion?,
    val max: KernelVersion?,
    val rawMin: String?,
    val rawMax: String?,
)

/**
 * Declarative frontend matching rule for a schema v2 strategy (or normalized
 * v1 exact profile). Populated constraints are AND-ed; `kernels` entries with
 * the same KMI are OR-ed.
 */
data class StrategyMatchRule(
    val unameExact: String? = null,
    val kernels: List<KernelRange> = emptyList(),
    val sdkMin: Int? = null,
    val sdkMax: Int? = null,
    val securityPatchMax: String? = null,
    val excludeBrands: List<String> = emptyList(),
    val any: Boolean = false,
) {
    fun evaluate(facts: DeviceFacts): MatchOutcome {
        if (unameExact != null) {
            return if (facts.unameRelease == unameExact) {
                MatchOutcome.Matched("exact uname match")
            } else {
                MatchOutcome.Rejected("uname mismatch")
            }
        }
        val declared = kernels.isNotEmpty() || sdkMin != null || sdkMax != null ||
            securityPatchMax != null || excludeBrands.isNotEmpty() || any
        if (!declared) return MatchOutcome.Rejected("empty match rule")

        val reasons = mutableListOf<String>()
        if (kernels.isNotEmpty()) {
            val parsedRanges = ArrayList<ParsedKernelRange>(kernels.size)
            for (range in kernels) {
                val kmi = range.kmi.trim()
                if (!KmiRegex.matches(kmi)) {
                    return MatchOutcome.Rejected("invalid kernels.kmi: ${range.kmi}")
                }
                val min = range.min?.let { text ->
                    if (text.isBlank()) {
                        return MatchOutcome.Rejected("invalid kernels.min: $text")
                    }
                    KernelVersion.parse(text)
                        ?: return MatchOutcome.Rejected("invalid kernels.min: $text")
                }
                val max = range.max?.let { text ->
                    if (text.isBlank()) {
                        return MatchOutcome.Rejected("invalid kernels.max: $text")
                    }
                    val parsed = KernelVersion.parse(text)
                        ?: return MatchOutcome.Rejected("invalid kernels.max: $text")
                    // Treat "6.18" (no patch component) as covering the whole 6.18.x line.
                    if (text.count { it == '.' } < 2) {
                        KernelVersion(parsed.major, parsed.minor, Int.MAX_VALUE)
                    } else {
                        parsed
                    }
                }
                if (min != null && max != null && min > max) {
                    return MatchOutcome.Rejected("invalid kernels range for $kmi")
                }
                parsedRanges += ParsedKernelRange(kmi, min, max, range.min, range.max)
            }
            val actualKmi = facts.kmi ?: return MatchOutcome.Rejected("kmi unknown")
            val actualVersion = facts.kernelVersion
                ?: return MatchOutcome.Rejected("kernel version unknown")
            val matched = parsedRanges.firstOrNull { range ->
                val minOk = range.min?.let { actualVersion >= it } ?: true
                val maxOk = range.max?.let { actualVersion <= it } ?: true
                range.kmi == actualKmi && minOk && maxOk
            } ?: run {
                val knownKmi = parsedRanges.any { it.kmi == actualKmi }
                return if (knownKmi) {
                    MatchOutcome.Rejected("kernel $actualVersion outside $actualKmi range")
                } else {
                    MatchOutcome.Rejected("kmi $actualKmi not in ${kernels.map { it.kmi }}")
                }
            }
            reasons += "kmi=$actualKmi"
            matched.rawMin?.let { reasons += ">=$it" }
            matched.rawMax?.let { reasons += "<=$it" }
        }
        if (sdkMin != null && facts.sdkInt > 0 && facts.sdkInt < sdkMin) {
            return MatchOutcome.Rejected("sdk ${facts.sdkInt} < $sdkMin")
        }
        if (sdkMax != null && facts.sdkInt > 0 && facts.sdkInt > sdkMax) {
            return MatchOutcome.Rejected("sdk ${facts.sdkInt} > $sdkMax")
        }
        if (securityPatchMax != null && facts.securityPatch.isNotBlank()) {
            if (facts.securityPatch > securityPatchMax) {
                return MatchOutcome.Rejected("patch ${facts.securityPatch} > $securityPatchMax")
            }
            reasons += "patch<=$securityPatchMax"
        }
        if (excludeBrands.isNotEmpty() && facts.brand.isNotBlank()) {
            val lower = facts.brand.lowercase()
            if (excludeBrands.any { it.equals(lower, ignoreCase = true) }) {
                return MatchOutcome.Rejected("brand ${facts.brand} excluded")
            }
        }
        val label = if (reasons.isEmpty()) "generic fallback" else reasons.joinToString(", ")
        return MatchOutcome.Matched(label)
    }

    private companion object {
        val KmiRegex = Regex("""^android\d+-\d+\.\d+$""")
    }
}

/** Normalized descriptor for either a schema v1 exact profile or a schema v2 strategy. */
data class StrategyDescriptor(
    val schemaVersion: Int,
    val id: String,
    val title: String,
    val frontend: FrontendKind,
    val backend: BackendKind,
    val route: RouteKind?,
    val fallbackRoute: RouteKind?,
    val match: StrategyMatchRule,
    val tier: StrategyTier,
    val priority: Int,
    val autoProbe: Boolean,
    val stopChainOnDirty: Boolean,
    val recommendShizuku: Boolean,
    val source: StrategySource,
    val sourceFile: String? = null,
    val rawProfile: ValueMap? = null,
    val requirements: Set<StrategyRequirement> = emptySet(),
) {
    val pipelineAvailable: Boolean
        get() = ComponentAvailability.frontendAvailable(frontend) &&
            ComponentAvailability.backendAvailable(backend)
}

/** One evaluated strategy against [DeviceFacts]. */
data class StrategyCandidate(
    val descriptor: StrategyDescriptor,
    val matchOutcome: MatchOutcome,
    val lastSucceeded: Boolean = false,
    val unmetRequirements: Set<StrategyRequirement> = emptySet(),
) {
    val isMatched: Boolean get() = matchOutcome is MatchOutcome.Matched

    val isRunnable: Boolean get() = isMatched && descriptor.pipelineAvailable

    val matchReason: String
        get() = when (matchOutcome) {
            is MatchOutcome.Matched -> matchOutcome.reason
            is MatchOutcome.Rejected -> matchOutcome.reason
        }
}

/** Deterministic ordering for the auto-probe queue and strategy picker UI. */
object StrategyRanker {
    fun evaluateAll(
        descriptors: List<StrategyDescriptor>,
        facts: DeviceFacts,
        lastSucceededId: String? = null,
    ): List<StrategyCandidate> = descriptors
        .map { desc ->
            val match = desc.match.evaluate(facts)
            val unmet = desc.requirements.filterNot { it.isSatisfiedBy(facts) }.toSet()
            val outcome = if (match is MatchOutcome.Matched && unmet.isNotEmpty()) {
                val tokens = unmet.map { it.token }.sorted().joinToString(", ")
                MatchOutcome.Rejected("requires $tokens")
            } else {
                match
            }
            StrategyCandidate(
                descriptor = desc,
                matchOutcome = outcome,
                lastSucceeded = lastSucceededId != null && desc.id == lastSucceededId,
                unmetRequirements = unmet,
            )
        }
        .sortedWith(CandidateComparator)

    /**
     * Builds the ordered execution queue:
     * - When [pinnedStrategyId] is set, only that runnable strategy runs.
     * - Otherwise all runnable strategies with `autoProbe == true` run in
     *   ranked order; tier is not an implicit opt-in or exclusion.
     */
    fun buildQueue(
        evaluated: List<StrategyCandidate>,
        pinnedStrategyId: String? = null,
    ): List<StrategyCandidate> {
        if (pinnedStrategyId != null) {
            return evaluated.filter { it.descriptor.id == pinnedStrategyId && it.isRunnable }
        }
        return evaluated.filter { it.isRunnable && it.descriptor.autoProbe }
    }

    private val CandidateComparator = compareByDescending<StrategyCandidate> { it.isRunnable }
        .thenByDescending { it.isMatched }
        .thenByDescending { it.lastSucceeded }
        .thenByDescending { it.descriptor.source.sortRank }
        .thenByDescending { it.descriptor.tier.sortRank }
        .thenByDescending { it.descriptor.priority }
        .thenBy { it.descriptor.id }
}
