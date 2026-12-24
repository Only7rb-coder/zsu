package com.zsu.zsu.ghostlock.data

import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.profile.BackendRegistry
import com.zsu.zsu.ghostlock.data.profile.Cve2026_43499Spec

/**
 * Encoding/decoding for the attack step status file written by the app while a
 * native run reports steps over stdio. Parameterized by backend step list so
 * non-43499 backends report and recover their own step sequences cleanly.
 */
object RunStateCodec {
    /** Default step list for the cve_2026_43499 backend. */
    val Steps: List<String> = Cve2026_43499Spec.runSteps

    const val NotStarted = "not_start"
    const val InProgress = "in_progress"
    const val Completed = "completed"

    fun initial(
        updatedAt: Long,
        steps: List<String> = Steps,
        backend: String = BackendKind.Cve2026_43499.token,
        strategyId: String? = null,
    ): String = encode(
        steps = steps.associateWith { NotStarted },
        updatedAt = updatedAt,
        backend = backend,
        strategyId = strategyId,
    )

    fun encode(
        steps: Map<String, String>,
        updatedAt: Long,
        backend: String = BackendKind.Cve2026_43499.token,
        strategyId: String? = null,
    ): String = buildString {
        append("{\n")
        append("  \"schema_version\": 2,\n")
        append("  \"backend\": \"").append(backend).append("\",\n")
        if (!strategyId.isNullOrBlank()) {
            append("  \"strategy_id\": \"").append(strategyId).append("\",\n")
        }
        append("  \"updated_at\": ").append(updatedAt).append(",\n")
        append("  \"steps\": {\n")
        val entries = steps.entries.toList()
        entries.forEachIndexed { index, (key, value) ->
            append("    \"").append(key).append("\": \"").append(value).append('"')
            if (index + 1 < entries.size) append(',')
            append('\n')
        }
        append("  }\n}\n")
    }

    /**
     * The earliest step left `in_progress` (a panic mid-step), or null.
     * Resolves step ordering from [orderedSteps], falling back to the backend
     * declared in the persisted state file, then [Steps].
     */
    fun parseStuckStep(text: String, orderedSteps: List<String>? = null): String? {
        val root = HoconSupport.parseValue(text) as? Map<*, *> ?: return null
        val steps = root["steps"] as? Map<*, *> ?: return null
        val order = orderedSteps ?: run {
            val backendToken = root["backend"] as? String
            val backend = BackendKind.fromToken(backendToken)
            if (backend != null) BackendRegistry.specFor(backend).runSteps else Steps
        }
        return order.firstOrNull { (steps[it] as? String) == InProgress }
            ?: steps.entries.firstOrNull { (_, v) -> v == InProgress }?.key?.toString()
    }
}
