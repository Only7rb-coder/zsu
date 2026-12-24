package com.zsu.zsu.ghostlock.data.profile

/** Outcome of executing a single strategy in a probe queue. */
sealed interface ProbeOutcome {
    /** Privilege escalation + handoff succeeded; stop queue and remember winner. */
    data object Succeeded : ProbeOutcome

    /** Pre-flight rejected cleanly (e.g. patched / unsupported); safe to try next. */
    data class CleanSkip(val reason: String) : ProbeOutcome

    /** Attempt failed cleanly with no kernel corruption; safe to try next. */
    data class CleanFailure(val reason: String) : ProbeOutcome

    /** Dirty/unknown failure or timeout; halt chain when `stopChainOnDirty` is set. */
    data class DirtyFailure(val exitCode: Int, val reason: String) : ProbeOutcome
}

data class ProbeAttemptRecord(
    val candidate: StrategyCandidate,
    val outcome: ProbeOutcome,
)

data class ProbeSessionResult(
    val succeeded: StrategyCandidate?,
    val attempts: List<ProbeAttemptRecord>,
    val abortedDirty: Boolean,
) {
    val exitCode: Int
        get() = when {
            succeeded != null -> 0
            else -> when (val last = attempts.lastOrNull()?.outcome) {
                is ProbeOutcome.DirtyFailure -> last.exitCode.takeIf { it != 0 } ?: 1
                else -> 1
            }
        }
}

/**
 * Pure multi-strategy probe orchestrator (KingRoot-style auto-probing with
 * strict dirty-state circuit breaking so unsafe failures never cascade).
 */
object ProbeOrchestrator {
    inline fun runQueue(
        queue: List<StrategyCandidate>,
        onAttemptStart: (index: Int, total: Int, candidate: StrategyCandidate) -> Unit = { _, _, _ -> },
        onAttemptFinished: (index: Int, total: Int, record: ProbeAttemptRecord) -> Unit = { _, _, _ -> },
        execute: (StrategyCandidate) -> ProbeOutcome,
    ): ProbeSessionResult {
        val attempts = mutableListOf<ProbeAttemptRecord>()
        val total = queue.size
        for ((index, candidate) in queue.withIndex()) {
            onAttemptStart(index, total, candidate)
            val outcome = execute(candidate)
            val record = ProbeAttemptRecord(candidate, outcome)
            attempts += record
            onAttemptFinished(index, total, record)
            when (outcome) {
                ProbeOutcome.Succeeded ->
                    return ProbeSessionResult(succeeded = candidate, attempts = attempts, abortedDirty = false)

                is ProbeOutcome.CleanSkip, is ProbeOutcome.CleanFailure -> continue

                is ProbeOutcome.DirtyFailure -> {
                    if (candidate.descriptor.stopChainOnDirty) {
                        return ProbeSessionResult(succeeded = null, attempts = attempts, abortedDirty = true)
                    }
                }
            }
        }
        return ProbeSessionResult(succeeded = null, attempts = attempts, abortedDirty = false)
    }
}
