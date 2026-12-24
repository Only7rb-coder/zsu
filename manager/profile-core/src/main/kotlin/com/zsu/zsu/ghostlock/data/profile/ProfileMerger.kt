package com.zsu.zsu.ghostlock.data.profile

import com.zsu.zsu.ghostlock.data.ValueMap
import com.zsu.zsu.ghostlock.data.asValueMap
import com.zsu.zsu.ghostlock.data.copyValue
import com.zsu.zsu.ghostlock.data.deepMergeValues
import com.zsu.zsu.ghostlock.data.mutableChild
import com.zsu.zsu.ghostlock.data.route.RouteKind
import com.zsu.zsu.ghostlock.data.valueMapOf

/**
 * Pure merge of the profile layers, lifted out of the Android controller so the
 * app and the Gradle exporter share one implementation. All inputs are already
 * loaded value maps; this class performs no IO.
 */
object ProfileMerger {
    private val RouteNames: List<String> = RouteKind.entries.map { it.token }

    /**
     * common execution preset -> built-in -> imported -> sparse override, then
     * the session CPU pair is forced in and the selected route groups are filled.
     */
    fun resolveMerged(
        deviceRelease: String,
        builtin: ValueMap?,
        imported: ValueMap?,
        overrides: ValueMap?,
        tuningExecution: ValueMap?,
        pair: CpuPairView?,
        routePresets: Map<String, ValueMap>,
    ): ValueMap {
        val defaults = valueMapOf("release" to deviceRelease).apply {
            if (tuningExecution != null) put("execution", tuningExecution.copyValue())
        }
        val resolved = mergeSource(
            mergeSource(
                if (builtin == null) defaults else deepMergeValues(defaults, builtin),
                imported,
            ),
            overrides,
        )
        val version = SchemaNormalizer.schemaVersionOf(resolved)
        resolved["schema_version"] = version
        resolved["release"] = deviceRelease
        if (pair != null) {
            applySelectedCpus(resolved, pair)
        }
        fillRouteExecutionDefaults(resolved, routePresets)
        validateResolved(resolved, deviceRelease, version)
        return resolved
    }

    private fun applySelectedCpus(resolved: ValueMap, pair: CpuPairView) {
        resolved.mutableChild("execution")["selected_cpus"] = valueMapOf(
            "main" to pair.main.toLong(),
            "consumer" to pair.consumer.toLong(),
        )
    }

    /** Fills the route-tuning groups absent from the profile from the presets. */
    fun fillRouteExecutionDefaults(profile: ValueMap, routePresets: Map<String, ValueMap>) {
        val execution = profile["execution"].asValueMap() ?: return
        val routes = execution.mutableChild("routes")
        for (route in RouteNames) {
            val defaults = routePresets[route] ?: continue
            val existing = routes[route].asValueMap()
            if (existing == null) {
                routes[route] = defaults.copyValue()
                continue
            }
            for ((key, value) in defaults) {
                if (!existing.containsKey(key)) existing[key] = value.copyValue()
            }
        }
    }

    /**
     * Route objects hold exactly one branch. An incoming branch that differs
     * from the base replaces it (the old geometry belongs to the old route),
     * while the same branch merges field-wise.
     */
    private fun mergeRouteObjects(base: ValueMap?, incoming: Map<*, *>?): ValueMap? {
        if (incoming == null) return base
        val incomingBranch = incoming.keys.filterIsInstance<String>()
            .firstOrNull { it in RouteNames } ?: return base
        val incomingBody = incoming[incomingBranch].asValueMap() ?: valueMapOf()
        val baseBranch = base?.keys?.toList()?.firstOrNull { it in RouteNames }
        return when {
            baseBranch == incomingBranch -> valueMapOf(
                incomingBranch to deepMergeValues(
                    base[incomingBranch].asValueMap() ?: valueMapOf(),
                    incomingBody,
                ),
            )

            else -> valueMapOf(incomingBranch to incomingBody)
        }
    }

    /** deepMerge plus branch-replacement semantics for route/fallback.route. */
    private fun mergeSource(base: ValueMap, incoming: ValueMap?): ValueMap {
        val baseRoute = base["route"].asValueMap()?.copyValue().asValueMap()
        val baseFallbackRoute = base["fallback"].asValueMap()
            ?.get("route").asValueMap()?.copyValue().asValueMap()
        val merged = deepMergeValues(base, incoming)
        if (incoming == null) return merged
        incoming["route"].asValueMap()?.let { route ->
            mergeRouteObjects(baseRoute, route)?.let { merged["route"] = it }
        }
        incoming["fallback"].asValueMap()?.get("route").asValueMap()?.let { fallbackRoute ->
            val fallback = merged["fallback"].asValueMap() ?: return@let
            mergeRouteObjects(baseFallbackRoute, fallbackRoute)?.let { fallback["route"] = it }
        }
        return merged
    }

    private fun validateResolved(profile: ValueMap, release: String, schemaVersion: Int) {
        require(profile["release"] == release) { "profile release mismatch" }
        require(SchemaNormalizer.isSupportedVersion(schemaVersion)) {
            "unsupported schema_version $schemaVersion"
        }
        if (schemaVersion == 1) {
            require((profile["kernel_major"] as? Number)?.toInt() in 5..6) { "invalid kernel_major" }
        }
        require(profile.containsKey("execution")) { "missing execution tuning" }
    }
}

/** Minimal CPU pair the merger needs; keeps the app's domain type out of core. */
data class CpuPairView(val main: Int, val consumer: Int)
