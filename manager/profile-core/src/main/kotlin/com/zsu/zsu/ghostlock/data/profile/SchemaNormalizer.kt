package com.zsu.zsu.ghostlock.data.profile

import com.zsu.zsu.ghostlock.data.ValueMap
import com.zsu.zsu.ghostlock.data.asValueList
import com.zsu.zsu.ghostlock.data.asValueMap
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.FrontendKind
import com.zsu.zsu.ghostlock.data.route.RouteKind

/**
 * Normalizes HOCON documents carrying `schema_version = 1` (legacy exact
 * cve_2026_43499 profile) or `schema_version = 2` (multi-backend strategy with
 * declarative match rules) into a single [StrategyDescriptor] model.
 */
object SchemaNormalizer {
    const val MinSchemaVersion = 1
    const val MaxSchemaVersion = 2

    fun schemaVersionOf(entry: Map<*, *>): Int =
        (entry["schema_version"] as? Number)?.toInt() ?: 1

    fun isSupportedVersion(version: Int): Boolean = version in MinSchemaVersion..MaxSchemaVersion

    /**
     * Parses one HOCON entry into a [StrategyDescriptor], or returns null when
     * the schema version or required identity fields are unsupported/missing.
     */
    fun parse(
        entry: ValueMap,
        source: StrategySource,
        sourceFile: String? = null,
    ): StrategyDescriptor? {
        val version = schemaVersionOf(entry)
        if (!isSupportedVersion(version)) return null
        return when (version) {
            1 -> parseV1(entry, source, sourceFile)
            2 -> parseV2(entry, source, sourceFile)
            else -> null
        }
    }

    private fun parseV1(
        entry: ValueMap,
        source: StrategySource,
        sourceFile: String?,
    ): StrategyDescriptor? {
        val release = (entry["release"] as? String)?.takeIf { it.isNotBlank() } ?: return null
        val routeToken = entry["route"].asValueMap()?.keys?.firstOrNull { RouteKind.fromToken(it) != null }
        val fallbackToken = entry["fallback"].asValueMap()?.get("to") as? String
        return StrategyDescriptor(
            schemaVersion = 1,
            id = release,
            title = release,
            frontend = FrontendKind.RootChild,
            backend = BackendKind.Cve2026_43499,
            route = RouteKind.fromToken(routeToken),
            fallbackRoute = RouteKind.fromToken(fallbackToken),
            match = StrategyMatchRule(unameExact = release),
            tier = StrategyTier.EXACT_VERIFIED,
            priority = 100,
            autoProbe = true,
            stopChainOnDirty = true,
            recommendShizuku = (entry["recommend_shizuku"] as? Number)?.toLong() == 1L,
            source = source,
            sourceFile = sourceFile,
            rawProfile = entry,
        )
    }

    private fun parseV2(
        entry: ValueMap,
        source: StrategySource,
        sourceFile: String?,
    ): StrategyDescriptor? {
        val id = (entry["id"] as? String)?.takeIf { it.isNotBlank() }
            ?: (entry["release"] as? String)?.takeIf { it.isNotBlank() }
            ?: return null
        val title = (entry["title"] as? String)?.takeIf { it.isNotBlank() } ?: id

        val pipeline = entry["pipeline"].asValueMap()
        val backendToken = (pipeline?.get("backend") as? String)
            ?: (entry["backend"] as? String)
            ?: BackendKind.Cve2026_43499.token
        val backend = BackendKind.fromToken(backendToken) ?: return null
        val spec = BackendRegistry.specFor(backend)

        val frontendToken = (pipeline?.get("frontend") as? String)
            ?: (entry["frontend"] as? String)
        val frontend = if (frontendToken != null) {
            FrontendKind.fromToken(frontendToken) ?: return null
        } else {
            spec.defaultFrontend
        }

        val routeToken = (pipeline?.get("route") as? String)
            ?: entry["route"].asValueMap()?.keys?.firstOrNull { RouteKind.fromToken(it) != null }
        val fallbackToken = (pipeline?.get("fallback") as? String)
            ?: (entry["fallback"].asValueMap()?.get("to") as? String)

        val matchNode = entry["match"].asValueMap()
        val match = if (matchNode != null) {
            parseMatchRule(matchNode)
        } else {
            val release = (entry["release"] as? String)?.takeIf { it.isNotBlank() }
            if (release != null) {
                StrategyMatchRule(unameExact = release)
            } else {
                StrategyMatchRule(any = true)
            }
        }

        val strategyNode = entry["strategy"].asValueMap()
        val tier = StrategyTier.fromToken(strategyNode?.get("tier") as? String)
            ?: if (match.unameExact != null) StrategyTier.EXACT_VERIFIED else StrategyTier.GENERIC
        val priority = (strategyNode?.get("priority") as? Number)?.toInt()
            ?: if (tier == StrategyTier.EXACT_VERIFIED) 100 else 50
        val autoProbe = (strategyNode?.get("auto_probe") as? Boolean)
            ?: (tier != StrategyTier.EXPERIMENTAL)
        val stopChainOnDirty = (strategyNode?.get("stop_chain_on_dirty") as? Boolean) ?: true
        val recommendShizuku = when (val rec = strategyNode?.get("recommend_shizuku") ?: entry["recommend_shizuku"]) {
            is Boolean -> rec
            is Number -> rec.toLong() == 1L
            else -> false
        }
        val requirements = entry["requires"].asValueList().orEmpty()
            .mapNotNull { StrategyRequirement.fromToken(it as? String) }
            .toSet()

        return StrategyDescriptor(
            schemaVersion = 2,
            id = id,
            title = title,
            frontend = frontend,
            backend = backend,
            route = RouteKind.fromToken(routeToken),
            fallbackRoute = RouteKind.fromToken(fallbackToken),
            match = match,
            tier = tier,
            priority = priority,
            autoProbe = autoProbe,
            stopChainOnDirty = stopChainOnDirty,
            recommendShizuku = recommendShizuku,
            source = source,
            sourceFile = sourceFile,
            rawProfile = entry,
            requirements = requirements,
        )
    }

    private fun parseMatchRule(node: ValueMap): StrategyMatchRule = StrategyMatchRule(
        unameExact = (node["uname_exact"] as? String)?.takeIf { it.isNotBlank() },
        kernels = parseKernelRanges(node),
        sdkMin = (node["sdk_min"] as? Number)?.toInt(),
        sdkMax = (node["sdk_max"] as? Number)?.toInt(),
        securityPatchMax = (node["security_patch_max"] as? String)?.takeIf { it.isNotBlank() },
        excludeBrands = node["exclude_brands"].asValueList().orEmpty()
            .mapNotNull { (it as? String)?.takeIf(String::isNotBlank) },
        any = (node["any"] as? Boolean) == true,
    )

    private fun parseKernelRanges(node: ValueMap): List<KernelRange> {
        if (!node.containsKey("kernels")) return emptyList()
        val list = node["kernels"].asValueList()
            ?: return listOf(KernelRange(kmi = ""))
        return list.map { item ->
            val entry = item.asValueMap()
            KernelRange(
                kmi = (entry?.get("kmi") as? String)?.trim().orEmpty(),
                min = if (entry != null && entry.containsKey("min")) {
                    (entry["min"] as? String)?.trim() ?: ""
                } else {
                    null
                },
                max = if (entry != null && entry.containsKey("max")) {
                    (entry["max"] as? String)?.trim() ?: ""
                } else {
                    null
                },
            )
        }
    }
}
