package com.zsu.zsu.ghostlock.data.profile

import com.zsu.zsu.ghostlock.data.asValueList
import com.zsu.zsu.ghostlock.data.asValueMap
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.FrontendKind
import com.zsu.zsu.ghostlock.data.route.RouteKind

/** Named PRIV1 v2 wire section carrying key -> 64-bit value pairs. */
data class WireSection(
    val name: String,
    val entries: List<Pair<String, ULong>>,
)

/**
 * Capability flags exposed by each backend so the UI gates backend-specific
 * controls (CPU pair, safe mode, fallback route, offline image extraction)
 * without hardcoding backend enum checks in Compose screens.
 */
data class BackendCapabilities(
    val needsCpuPair: Boolean,
    val supportsFallbackRoute: Boolean,
    val supportsOfflineImageExtract: Boolean,
    val supportsLegacyV1Import: Boolean,
    val supportsAutoProbe: Boolean = true,
) {
    companion object {
        /** Empty capabilities when no backend is active or matched. */
        val None = BackendCapabilities(
            needsCpuPair = false,
            supportsFallbackRoute = false,
            supportsOfflineImageExtract = false,
            supportsLegacyV1Import = false,
            supportsAutoProbe = false,
        )
    }
}

enum class FieldValueKind { INT, BOOL, ENUM, TEXT }

/** Metadata for one editable field owned by a backend or route. */
data class FieldDescriptor(
    val path: String,
    val kind: FieldValueKind = FieldValueKind.INT,
    val required: Boolean = false,
    val enumOptions: List<String> = emptyList(),
)

/**
 * Modular contract per exploit backend. Consolidates capabilities, allowed
 * routes/frontends, validation, wire section encoding, and run-step metadata
 * in one place.
 */
interface BackendProfileSpec {
    val kind: BackendKind
    val defaultFrontend: FrontendKind
    val allowedFrontends: Set<FrontendKind>
    val allowedRoutes: List<RouteKind>
    val capabilities: BackendCapabilities
    val runSteps: List<String>
    val allowedTopLevelKeys: Set<String>
    val generalExecutionPaths: List<String>

    fun validate(
        profile: Map<String, Any?>,
        route: String?,
        fallbackTo: String?,
    ): List<ConfigError>

    /** Encodes backend-private config entries into named PRIV1 v2 wire sections. */
    fun extraWireSections(profile: Map<String, Any?>): List<WireSection> = emptyList()
}

object BackendRegistry {
    val CommonV2TopLevelKeys: Set<String> = setOf(
        "schema_version", "id", "title", "release", "kernel_major",
        "frontend", "backend", "pipeline", "match", "strategy",
        "recommend_shizuku", "route", "fallback", "config", "execution",
        "requires",
    )

    val CommonHandoffExecutionPaths: List<String> = listOf(
        "execution.handoff.pre_dispatch_settle_ms",
        "execution.handoff.module_poll_attempts",
        "execution.handoff.module_poll_interval_ms",
        "execution.handoff.enforce_poll_attempts",
        "execution.handoff.enforce_poll_interval_ms",
    )

    fun specFor(kind: BackendKind): BackendProfileSpec = when (kind) {
        BackendKind.Cve2026_43499 -> Cve2026_43499Spec
        BackendKind.Cve2026_64560 -> GenericPlaceholderBackendSpec(BackendKind.Cve2026_64560)
        BackendKind.Cve2026_145930 -> DirtyWrapSpec
    }

    fun allSpecs(): List<BackendProfileSpec> = BackendKind.entries.map(::specFor)
}

/** Existing PI-futex backend (`cve_2026_43499`) spec. */
object Cve2026_43499Spec : BackendProfileSpec {
    override val kind: BackendKind = BackendKind.Cve2026_43499
    override val defaultFrontend: FrontendKind = FrontendKind.RootChild
    override val allowedFrontends: Set<FrontendKind> = setOf(FrontendKind.RootChild)
    override val allowedRoutes: List<RouteKind> = listOf(
        RouteKind.TCP_ZEROCOPY,
        RouteKind.SELECT_STACK,
        RouteKind.MULTICAST_WAITER,
    )
    override val capabilities: BackendCapabilities = BackendCapabilities(
        needsCpuPair = true,
        supportsFallbackRoute = true,
        supportsOfflineImageExtract = true,
        supportsLegacyV1Import = true,
        supportsAutoProbe = true,
    )
    override val runSteps: List<String> = listOf("w1a", "w1b", "w2a", "w2b", "w3a", "w3b", "w3c")

    override val allowedTopLevelKeys: Set<String> = BackendRegistry.CommonV2TopLevelKeys + setOf(
        "kernelsnitch", "task_struct", "cred", "offset",
        "kernel_phys_load", "kernel_phys_offset",
    )

    override val generalExecutionPaths: List<String> = listOf(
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
    ) + BackendRegistry.CommonHandoffExecutionPaths

    override fun validate(
        profile: Map<String, Any?>,
        route: String?,
        fallbackTo: String?,
    ): List<ConfigError> = ProfileResolver.validateCve202643499(profile, route, fallbackTo)
}

/**
 * Backend-owned DirtyWrap KMI module catalog. Supported GKI KMIs map to
 * `dirtywrap-<kmi>.ko`; shared by profile validation and App artifact staging.
 */
object DirtyWrapModuleCatalog {
    val kmis: List<String> = listOf(
        "android12-5.10",
        "android13-5.10",
        "android13-5.15",
        "android14-5.15",
        "android14-6.1",
        "android15-6.6",
        "android16-6.12",
        "android17-6.18",
    )

    fun filenameFor(kmi: String): String? =
        if (kmi in kmis) "dirtywrap-$kmi.ko" else null

    fun isSupported(kmi: String): Boolean = kmi in kmis
}

/**
 * DirtyWrap backend (`cve_2026_145930`): no PI middleware, so no route or
 * fallback, and its config carries only the two typed timeout settings.
 */
object DirtyWrapSpec : BackendProfileSpec {
    private val ConfigKeys: List<String> = listOf(
        "trigger_timeout_ms", "helper_timeout_ms",
    )
    private const val MinTimeoutMs = 1L
    private const val MaxTimeoutMs = 600000L

    override val kind: BackendKind = BackendKind.Cve2026_145930
    override val defaultFrontend: FrontendKind = FrontendKind.UmhForward
    override val allowedFrontends: Set<FrontendKind> = setOf(FrontendKind.UmhForward)
    override val allowedRoutes: List<RouteKind> = emptyList()
    override val capabilities: BackendCapabilities = BackendCapabilities(
        needsCpuPair = false,
        supportsFallbackRoute = false,
        supportsOfflineImageExtract = false,
        supportsLegacyV1Import = false,
        supportsAutoProbe = false,
    )
    override val runSteps: List<String> = listOf(
        "preflight", "patch_helper", "patch_module", "patch_hook", "trigger", "disarm", "handoff",
    )

    override val allowedTopLevelKeys: Set<String> = BackendRegistry.CommonV2TopLevelKeys

    override val generalExecutionPaths: List<String> = BackendRegistry.CommonHandoffExecutionPaths

    override fun validate(
        profile: Map<String, Any?>,
        route: String?,
        fallbackTo: String?,
    ): List<ConfigError> {
        val errors = mutableListOf<ConfigError>()
        for (key in profile.keys) {
            if (key !in allowedTopLevelKeys) {
                errors += ConfigError(key, "unknown top-level key")
            }
        }
        val version = SchemaNormalizer.schemaVersionOf(profile)
        if (!SchemaNormalizer.isSupportedVersion(version)) {
            errors += ConfigError("schema_version", "unsupported schema_version $version")
        }
        val id = (profile["id"] as? String) ?: (profile["release"] as? String)
        if (id.isNullOrBlank()) {
            errors += ConfigError("id", "missing strategy id")
        }

        val pipeline = profile["pipeline"] as? Map<*, *>
        val pipelineFrontend = pipeline?.get("frontend")
        if (pipelineFrontend != null &&
            (pipelineFrontend !is String ||
                FrontendKind.fromToken(pipelineFrontend) != FrontendKind.UmhForward)
        ) {
            errors += ConfigError(
                "pipeline.frontend",
                "${kind.token} requires frontend ${FrontendKind.UmhForward.token}",
            )
        }
        val frontend = profile["frontend"]
        if (frontend != null &&
            (frontend !is String || FrontendKind.fromToken(frontend) != FrontendKind.UmhForward)
        ) {
            errors += ConfigError(
                "frontend",
                "${kind.token} requires frontend ${FrontendKind.UmhForward.token}",
            )
        }

        if (route != null || profile["route"] != null || pipeline?.get("route") != null) {
            errors += ConfigError("route", "${kind.token} does not support routes")
        }
        if ((fallbackTo != null && fallbackTo != "none") ||
            declaresFallback(profile["fallback"]) ||
            declaresFallback(pipeline?.get("fallback"))
        ) {
            errors += ConfigError("fallback.to", "${kind.token} does not support fallback routes")
        }

        when (val config = profile["config"]) {
            null -> errors += ConfigError("config", "missing config object")
            !is Map<*, *> -> errors += ConfigError("config", "config must be an object")
            else -> validateConfig(config, errors)
        }
        errors += ProfileResolver.validateRequires(profile)
        val declaredRequirements = profile["requires"].asValueList().orEmpty()
            .mapNotNull { StrategyRequirement.fromToken(it as? String) }
            .toSet()
        if (StrategyRequirement.KTLS_ENABLED !in declaredRequirements) {
            errors += ConfigError(
                "requires",
                "${kind.token} requires ${StrategyRequirement.KTLS_ENABLED.token}",
            )
        }
        return errors
    }

    private fun validateConfig(config: Map<*, *>, errors: MutableList<ConfigError>) {
        for (key in config.keys) {
            if (key !is String || key !in ConfigKeys) {
                errors += ConfigError("config.$key", "unknown key")
            }
        }
        for (key in ConfigKeys) {
            if (!config.containsKey(key)) {
                errors += ConfigError("config.$key", "missing")
                continue
            }
            val value = integralValue(config[key])
            if (value == null) {
                errors += ConfigError("config.$key", "must be an integer")
                continue
            }
            if (value < MinTimeoutMs) {
                errors += ConfigError("config.$key", "timeout must be between $MinTimeoutMs and $MaxTimeoutMs")
            } else if (value > MaxTimeoutMs) {
                errors += ConfigError("config.$key", "timeout must be between $MinTimeoutMs and $MaxTimeoutMs")
            }
        }
    }

    override fun extraWireSections(profile: Map<String, Any?>): List<WireSection> {
        val config = profile["config"] as? Map<*, *> ?: return emptyList()
        val entries = ArrayList<Pair<String, ULong>>(ConfigKeys.size)
        for (key in ConfigKeys) {
            val value = integralValue(config[key]) ?: return emptyList()
            if (value < 0L) return emptyList()
            entries += key to value.toULong()
        }
        return listOf(WireSection("backend.${kind.token}", entries))
    }

    private fun integralValue(value: Any?): Long? = when (value) {
        is Byte -> value.toLong()
        is Short -> value.toLong()
        is Int -> value.toLong()
        is Long -> value
        else -> null
    }

    private fun declaresFallback(node: Any?): Boolean = when (node) {
        null -> false
        is String -> node != "none"
        is Map<*, *> -> {
            val to = node["to"]
            node.containsKey("route") ||
                (to != null && to != "none") ||
                node.keys.any { it != "to" }
        }
        else -> true
    }
}

/**
 * Lightweight spec for non-43499 / generic strategy backends that do not
 * depend on `task_struct` / `cred` / `offset` kernel geometry.
 */
class GenericPlaceholderBackendSpec(
    override val kind: BackendKind,
    override val defaultFrontend: FrontendKind = FrontendKind.UmhForward,
    override val allowedFrontends: Set<FrontendKind> = setOf(FrontendKind.UmhForward, FrontendKind.RootChild),
    override val allowedRoutes: List<RouteKind> = emptyList(),
    override val runSteps: List<String> = listOf("probe", "exploit", "handoff"),
) : BackendProfileSpec {
    override val capabilities: BackendCapabilities = BackendCapabilities(
        needsCpuPair = false,
        supportsFallbackRoute = false,
        supportsOfflineImageExtract = false,
        supportsLegacyV1Import = false,
        supportsAutoProbe = true,
    )

    override val allowedTopLevelKeys: Set<String> = BackendRegistry.CommonV2TopLevelKeys

    override val generalExecutionPaths: List<String> = BackendRegistry.CommonHandoffExecutionPaths

    override fun validate(
        profile: Map<String, Any?>,
        route: String?,
        fallbackTo: String?,
    ): List<ConfigError> {
        val errors = mutableListOf<ConfigError>()
        for (key in profile.keys) {
            if (key !in allowedTopLevelKeys) {
                errors += ConfigError(key, "unknown top-level key")
            }
        }
        val version = SchemaNormalizer.schemaVersionOf(profile)
        if (!SchemaNormalizer.isSupportedVersion(version)) {
            errors += ConfigError("schema_version", "unsupported schema_version $version")
        }
        val id = (profile["id"] as? String) ?: (profile["release"] as? String)
        if (id.isNullOrBlank()) {
            errors += ConfigError("id", "missing strategy id")
        }
        if (route != null && allowedRoutes.isNotEmpty() && allowedRoutes.none { it.token == route }) {
            errors += ConfigError("route", "route $route is not supported by ${kind.token}")
        }
        if (fallbackTo != null && fallbackTo != "none" && !capabilities.supportsFallbackRoute) {
            errors += ConfigError("fallback.to", "${kind.token} does not support fallback routes")
        }
        errors += ProfileResolver.validateRequires(profile)
        return errors
    }

    override fun extraWireSections(profile: Map<String, Any?>): List<WireSection> {
        val config = profile["config"].asValueMap() ?: return emptyList()
        val entries = mutableListOf<Pair<String, ULong>>()
        fun walk(prefix: String, map: Map<*, *>) {
            for ((k, v) in map) {
                val path = if (prefix.isEmpty()) k.toString() else "$prefix.$k"
                when (v) {
                    is Map<*, *> -> walk(path, v)
                    is Number -> entries += path to v.toLong().toULong()
                    is Boolean -> entries += path to if (v) 1uL else 0uL
                }
            }
        }
        walk("", config)
        return if (entries.isEmpty()) emptyList() else listOf(WireSection("backend.${kind.token}", entries))
    }
}
