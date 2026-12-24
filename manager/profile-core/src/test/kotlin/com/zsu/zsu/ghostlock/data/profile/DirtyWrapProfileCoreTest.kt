package com.zsu.zsu.ghostlock.data.profile

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import com.zsu.zsu.ghostlock.data.HoconSupport
import com.zsu.zsu.ghostlock.data.NativeProfileDocument
import com.zsu.zsu.ghostlock.data.ValueMap
import com.zsu.zsu.ghostlock.data.asValueMap
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.FrontendKind
import com.zsu.zsu.ghostlock.data.route.RouteKind
import com.zsu.zsu.ghostlock.data.valueMapOf
import java.io.File

class DirtyWrapProfileCoreTest {
    private val strategyText = """
        schema_version = 2
        id = "dirtywrap-test"
        title = "DirtyWrap test"
        pipeline {
          backend = "cve_2026_145930"
        }
        requires = [ "ktls_enabled" ]
        strategy {
          tier = "generic"
          priority = 40
          auto_probe = false
        }
        config {
          trigger_timeout_ms = 1500
          helper_timeout_ms = 2000
        }
        execution {
          handoff {
            module_poll_attempts = 20
          }
        }
    """.trimIndent()

    private fun validConfig(): ValueMap = valueMapOf(
        "trigger_timeout_ms" to 1500L,
        "helper_timeout_ms" to 2000L,
    )

    private fun validProfile(
        config: Any? = validConfig(),
        pipeline: Any? = valueMapOf(
            "frontend" to FrontendKind.UmhForward.token,
            "backend" to BackendKind.Cve2026_145930.token,
        ),
    ): ValueMap = valueMapOf(
        "schema_version" to 2,
        "id" to "dirtywrap-test",
        "title" to "DirtyWrap test",
        "pipeline" to pipeline,
        "requires" to listOf("ktls_enabled"),
        "config" to config,
        "execution" to valueMapOf("handoff" to valueMapOf("module_poll_attempts" to 20)),
    )

    @Test
    fun `DirtyWrapSpec metadata mirrors the native catalog`() {
        val spec = BackendRegistry.specFor(BackendKind.Cve2026_145930)
        assertSame(DirtyWrapSpec, spec)
        assertEquals(BackendKind.Cve2026_145930, spec.kind)
        assertEquals(FrontendKind.UmhForward, spec.defaultFrontend)
        assertEquals(setOf(FrontendKind.UmhForward), spec.allowedFrontends)
        assertTrue(spec.allowedRoutes.isEmpty())
        assertEquals(
            BackendCapabilities(
                needsCpuPair = false,
                supportsFallbackRoute = false,
                supportsOfflineImageExtract = false,
                supportsLegacyV1Import = false,
                supportsAutoProbe = false,
            ),
            spec.capabilities,
        )
        assertEquals(
            listOf(
                "preflight", "patch_helper", "patch_module", "patch_hook",
                "trigger", "disarm", "handoff",
            ),
            spec.runSteps,
        )
        assertEquals(BackendRegistry.CommonV2TopLevelKeys, spec.allowedTopLevelKeys)
        assertEquals(BackendRegistry.CommonHandoffExecutionPaths, spec.generalExecutionPaths)
        assertTrue(BackendRegistry.allSpecs().any { it === DirtyWrapSpec })
        assertEquals(
            listOf(
                "android12-5.10",
                "android13-5.10",
                "android13-5.15",
                "android14-5.15",
                "android14-6.1",
                "android15-6.6",
                "android16-6.12",
                "android17-6.18",
            ),
            DirtyWrapModuleCatalog.kmis,
        )
        assertEquals("dirtywrap-android12-5.10.ko", DirtyWrapModuleCatalog.filenameFor("android12-5.10"))
        assertEquals("dirtywrap-android15-6.6.ko", DirtyWrapModuleCatalog.filenameFor("android15-6.6"))
        assertTrue(DirtyWrapModuleCatalog.isSupported("android17-6.18"))
        assertNull(DirtyWrapModuleCatalog.filenameFor("android11-5.4"))
        assertFalse(DirtyWrapModuleCatalog.isSupported("android18-6.18"))
    }

    @Test
    fun `DirtyWrapSpec accepts valid configs and boundaries`() {
        val spec = DirtyWrapSpec
        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(), null, null))

        val intConfig = valueMapOf(
            "trigger_timeout_ms" to 1,
            "helper_timeout_ms" to 600000,
        )
        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(config = intConfig), null, null))

        val maxConfig = valueMapOf(
            "trigger_timeout_ms" to 600000L,
            "helper_timeout_ms" to 600000L,
        )
        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(config = maxConfig), null, null))

        val minConfig = valueMapOf(
            "trigger_timeout_ms" to 1L,
            "helper_timeout_ms" to 1L,
        )
        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(config = minConfig), null, null))

        val noFrontend = valueMapOf("backend" to BackendKind.Cve2026_145930.token)
        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(pipeline = noFrontend), null, null))

        val topFrontend = valueMapOf(
            "frontend" to FrontendKind.UmhForward.token,
            "backend" to BackendKind.Cve2026_145930.token,
        )
        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(pipeline = topFrontend), null, null))
    }

    @Test
    fun `DirtyWrapSpec does not validate match KMI against backend catalog`() {
        val profile = validProfile().apply {
            this["match"] = valueMapOf(
                "kernels" to listOf(
                    valueMapOf("kmi" to "android18-6.18", "max" to "6.18.99"),
                ),
            )
        }
        assertEquals(emptyList<ConfigError>(), DirtyWrapSpec.validate(profile, null, null))
        assertEquals(emptyList<ConfigError>(), ProfileResolver.validateMerged(profile, null, null))
        val descriptor = requireNotNull(
            SchemaNormalizer.parse(profile, StrategySource.BUILTIN_GENERIC, "unknown-kmi.conf"),
        )
        val release = "6.18.1-android18-8-g000000000000-ab00000000-4k"
        assertTrue(descriptor.match.evaluate(DeviceFacts(release)) is MatchOutcome.Matched)
        assertNull(DirtyWrapModuleCatalog.filenameFor("android18-6.18"))
        assertFalse(DirtyWrapModuleCatalog.isSupported("android18-6.18"))
    }

    @Test
    fun `DirtyWrapSpec requires the ktls_enabled prerequisite token`() {
        val spec = DirtyWrapSpec
        val valid = validProfile()
        assertEquals(emptyList<ConfigError>(), spec.validate(valid, null, null))

        val missing = validProfile().apply { remove("requires") }
        assertTrue(spec.validate(missing, null, null).any { it.fieldPath == "requires" })

        val empty = validProfile().apply { this["requires"] = emptyList<String>() }
        assertTrue(spec.validate(empty, null, null).any { it.fieldPath == "requires" })

        val notList = validProfile().apply { this["requires"] = "ktls_enabled" }
        assertTrue(spec.validate(notList, null, null).any { it.fieldPath == "requires" })

        val nonString = validProfile().apply { this["requires"] = listOf(1) }
        val nonStringErrors = spec.validate(nonString, null, null)
        assertTrue(nonStringErrors.any { it.fieldPath == "requires[0]" })
        assertTrue(nonStringErrors.any { it.fieldPath == "requires" })

        val unknown = validProfile().apply {
            this["requires"] = listOf("not_a_requirement", "ktls_enabled")
        }
        val unknownErrors = spec.validate(unknown, null, null)
        assertTrue(unknownErrors.any { it.fieldPath == "requires[0]" })
        assertFalse(unknownErrors.any { it.fieldPath == "requires" })

        val parsed = requireNotNull(
            HoconSupport.parseValue(strategyText).asValueMap(),
        )
        val descriptor = requireNotNull(
            SchemaNormalizer.parse(parsed, StrategySource.BUILTIN_GENERIC, "dirtywrap-test.conf"),
        )
        assertEquals(setOf(StrategyRequirement.KTLS_ENABLED), descriptor.requirements)
    }

    @Test
    fun `DirtyWrapSpec validates schema id and top-level keys`() {
        val spec = DirtyWrapSpec
        val withUnknownTop = validProfile().apply { this["task_struct"] = valueMapOf("prio" to 1) }
        assertTrue(spec.validate(withUnknownTop, null, null).any { it.fieldPath == "task_struct" })

        val badSchema = validProfile().apply { this["schema_version"] = 3 }
        assertTrue(spec.validate(badSchema, null, null).any { it.fieldPath == "schema_version" })

        val noId = validProfile().apply { remove("id") }
        assertTrue(spec.validate(noId, null, null).any { it.fieldPath == "id" })

        val blankId = validProfile().apply { this["id"] = "   " }
        assertTrue(spec.validate(blankId, null, null).any { it.fieldPath == "id" })

        val releaseId = validProfile().apply {
            remove("id")
            this["release"] = "release-id"
        }
        assertEquals(emptyList<ConfigError>(), spec.validate(releaseId, null, null))
    }

    @Test
    fun `DirtyWrapSpec rejects wrong frontends routes and fallbacks`() {
        val spec = DirtyWrapSpec
        val badPipelineFrontend = validProfile(
            pipeline = valueMapOf(
                "frontend" to FrontendKind.RootChild.token,
                "backend" to BackendKind.Cve2026_145930.token,
            ),
        )
        assertTrue(spec.validate(badPipelineFrontend, null, null).any { it.fieldPath == "pipeline.frontend" })

        val badFrontend = validProfile().apply { this["frontend"] = FrontendKind.RootChild.token }
        assertTrue(spec.validate(badFrontend, null, null).any { it.fieldPath == "frontend" })

        assertTrue(spec.validate(validProfile(), "select_stack", null).any { it.fieldPath == "route" })
        val topRoute = validProfile().apply {
            this["route"] = valueMapOf("select_stack" to valueMapOf("waiter_shift" to 0))
        }
        assertTrue(spec.validate(topRoute, null, null).any { it.fieldPath == "route" })
        val pipelineRoute = validProfile(
            pipeline = valueMapOf(
                "backend" to BackendKind.Cve2026_145930.token,
                "route" to "select_stack",
            ),
        )
        assertTrue(spec.validate(pipelineRoute, null, null).any { it.fieldPath == "route" })

        assertTrue(spec.validate(validProfile(), null, "select_stack").any { it.fieldPath == "fallback.to" })
        val topFallback = validProfile().apply { this["fallback"] = valueMapOf("to" to "select_stack") }
        assertTrue(spec.validate(topFallback, null, null).any { it.fieldPath == "fallback.to" })
        val pipelineFallback = validProfile(
            pipeline = valueMapOf(
                "backend" to BackendKind.Cve2026_145930.token,
                "fallback" to "select_stack",
            ),
        )
        assertTrue(spec.validate(pipelineFallback, null, null).any { it.fieldPath == "fallback.to" })

        assertEquals(emptyList<ConfigError>(), spec.validate(validProfile(), null, "none"))
        val noneFallback = validProfile().apply { this["fallback"] = valueMapOf("to" to "none") }
        assertEquals(emptyList<ConfigError>(), spec.validate(noneFallback, null, null))
    }

    @Test
    fun `DirtyWrapSpec requires exact config keys with strict integer typing`() {
        val spec = DirtyWrapSpec
        fun errors(config: Any?): List<ConfigError> = spec.validate(
            valueMapOf(
                "schema_version" to 2,
                "id" to "dirtywrap-test",
                "pipeline" to valueMapOf("backend" to BackendKind.Cve2026_145930.token),
                "requires" to listOf("ktls_enabled"),
                "config" to config,
                "execution" to valueMapOf(),
            ),
            null,
            null,
        )

        assertTrue(errors(null).any { it.fieldPath == "config" })
        assertTrue(errors("nope").any { it.fieldPath == "config" })
        assertTrue(errors(listOf(1, 2)).any { it.fieldPath == "config" })

        for (key in listOf("trigger_timeout_ms", "helper_timeout_ms")) {
            val cfg = validConfig().apply { remove(key) }
            assertTrue(errors(cfg).any { it.fieldPath == "config.$key" && it.message == "missing" })
        }

        val unknown = validConfig().apply { this["extra"] = 1L }
        assertTrue(errors(unknown).any { it.fieldPath == "config.extra" && it.message == "unknown key" })

        for (value in listOf(true, false, "1", 1.5, 2.0, null)) {
            val cfg = validConfig().apply { this["trigger_timeout_ms"] = value }
            assertTrue(
                errors(cfg).any {
                    it.fieldPath == "config.trigger_timeout_ms" && it.message == "must be an integer"
                },
            )
        }

        for (value in listOf(0L, -1L, 600001L, Long.MAX_VALUE, Long.MIN_VALUE)) {
            for (key in listOf("trigger_timeout_ms", "helper_timeout_ms")) {
                val cfg = validConfig().apply { this[key] = value }
                assertTrue(errors(cfg).any { it.fieldPath == "config.$key" })
            }
        }

        for (value in listOf(1L, 600000L)) {
            for (key in listOf("trigger_timeout_ms", "helper_timeout_ms")) {
                val cfg = validConfig().apply { this[key] = value }
                assertEquals(emptyList<ConfigError>(), errors(cfg))
            }
        }
    }

    @Test
    fun `DirtyWrap extraWireSections emits only the fixed backend section`() {
        val spec = DirtyWrapSpec
        val withExtra = valueMapOf(
            "config" to validConfig().apply {
                this["unknown"] = 7L
                this["nested"] = valueMapOf("deep" to 9L)
            },
        )
        val section = spec.extraWireSections(withExtra).single()
        assertEquals("backend.cve_2026_145930", section.name)
        assertEquals(
            listOf(
                "trigger_timeout_ms" to 1500uL,
                "helper_timeout_ms" to 2000uL,
            ),
            section.entries,
        )

        val ints = valueMapOf(
            "config" to valueMapOf(
                "trigger_timeout_ms" to 1,
                "helper_timeout_ms" to 600000,
            ),
        )
        assertEquals(
            listOf(
                "trigger_timeout_ms" to 1uL,
                "helper_timeout_ms" to 600000uL,
            ),
            spec.extraWireSections(ints).single().entries,
        )

        assertTrue(spec.extraWireSections(valueMapOf()).isEmpty())
        assertTrue(spec.extraWireSections(valueMapOf("config" to "nope")).isEmpty())
        val missing = valueMapOf("config" to validConfig().apply { remove("helper_timeout_ms") })
        assertTrue(spec.extraWireSections(missing).isEmpty())
        for (key in listOf("trigger_timeout_ms", "helper_timeout_ms")) {
            for (bad in listOf(true, "1", 1.0, -1L, Long.MIN_VALUE, null)) {
                val profile = valueMapOf("config" to validConfig().apply { this[key] = bad })
                assertTrue(spec.extraWireSections(profile).isEmpty())
            }
        }
    }

    @Test
    fun `generic DirtyWrap strategy descriptor encodes exact native bytes`() {
        val map = requireNotNull(HoconSupport.parseValue(strategyText).asValueMap())
        val descriptor = requireNotNull(
            SchemaNormalizer.parse(map, StrategySource.BUILTIN_GENERIC, "dirtywrap-test.conf"),
        )
        assertEquals(2, descriptor.schemaVersion)
        assertEquals("dirtywrap-test", descriptor.id)
        assertEquals(FrontendKind.UmhForward, descriptor.frontend)
        assertEquals(BackendKind.Cve2026_145930, descriptor.backend)
        assertNull(descriptor.route)
        assertNull(descriptor.fallbackRoute)
        assertEquals(setOf(StrategyRequirement.KTLS_ENABLED), descriptor.requirements)
        assertTrue(descriptor.pipelineAvailable)
        assertFalse(descriptor.autoProbe)

        assertEquals(emptyList<ConfigError>(), ProfileResolver.validateMerged(map, null, null))
        assertTrue(ProfileResolver.validateMerged(map, "select_stack", null).any { it.fieldPath == "route" })
        assertTrue(ProfileResolver.validateMerged(map, null, "select_stack").any { it.fieldPath == "fallback.to" })

        val doc = NativeProfileDocument.fromStrategy(
            descriptor = descriptor,
            runtimeRelease = "6.6.118-dirtywrap-test",
            resolvedProfile = map,
        ) { path -> ProfileResolver.nativeValue(map, null, null, path) }
        val bytes = doc.toBinary()

        assertEquals(0x0D000721L, readU32(bytes, 0))
        assertEquals(2, readU16(bytes, 4))
        assertEquals(2, readU16(bytes, 6))
        assertEquals(3, readU16(bytes, 8))
        assertEquals(0, readU16(bytes, 10))

        val rawSections = sections(bytes)
        assertEquals(
            listOf("meta", "execution.handoff", "backend.cve_2026_145930"),
            rawSections.map { it.name },
        )
        assertTrue(rawSections.none { it.name.startsWith("route.") })
        assertEquals(
            listOf(
                "trigger_timeout_ms" to 1500L,
                "helper_timeout_ms" to 2000L,
            ),
            rawSections.first { it.name == "backend.cve_2026_145930" }.entries,
        )

        val decoded = requireNotNull(NativeProfileDocument.fromBinary(bytes))
        assertEquals("6.6.118-dirtywrap-test", decoded.release)
        assertEquals(2u.toUShort(), decoded.frontendKind)
        assertEquals(3u.toUShort(), decoded.backendKind)
        assertEquals(0u, decoded.routeKind)
        val decodedSection = decoded.extraSections.single()
        assertEquals("backend.cve_2026_145930", decodedSection.name)
        assertEquals(
            listOf(
                "trigger_timeout_ms" to 1500uL,
                "helper_timeout_ms" to 2000uL,
            ),
            decodedSection.entries,
        )
        assertArrayEquals(bytes, decoded.toBinary())
    }

    @Test
    fun `NativeProfile decoder ignores unknown DirtyWrap backend keys`() {
        val map = requireNotNull(HoconSupport.parseValue(strategyText).asValueMap())
        val descriptor = requireNotNull(SchemaNormalizer.parse(map, StrategySource.BUILTIN_GENERIC, "dirtywrap-test.conf"))
        val bytes = NativeProfileDocument.fromStrategy(descriptor, "6.6.118-dirtywrap-test", map) { path ->
            ProfileResolver.nativeValue(map, null, null, path)
        }.toBinary()
        val marker = "trigger_timeout_ms".toByteArray(Charsets.UTF_8)
        val at = bytes.lastIndexOfSubsequence(marker)
        assertTrue(at > 0)
        bytes[at] = 'x'.code.toByte()

        val decoded = requireNotNull(NativeProfileDocument.fromBinary(bytes))
        val section = decoded.extraSections.single()
        assertEquals("backend.cve_2026_145930", section.name)
        assertEquals(
            listOf("helper_timeout_ms" to 2000uL),
            section.entries,
        )
    }

    @Test
    fun `NativeProfile decoder enforces DirtyWrap and 43499 route rules`() {
        val dirtyBytes = NativeProfileDocument.from("6.6.118-dirtywrap-test", null, null) { null }
            .copy(frontendKind = 2u, backendKind = 3u)
            .toBinary()
        assertNotNull(NativeProfileDocument.fromBinary(dirtyBytes))

        for (route in listOf(1, 2, 3, 99)) {
            val bytes = dirtyBytes.copyOf()
            bytes[10] = route.toByte()
            bytes[11] = 0
            assertNull(NativeProfileDocument.fromBinary(bytes))
        }

        for (route in listOf("tcp_zerocopy", "select_stack", "multicast_waiter")) {
            val bytes = NativeProfileDocument.from("6.6.118-test", route, null) { null }.toBinary()
            val decoded = requireNotNull(NativeProfileDocument.fromBinary(bytes))
            assertEquals(RouteKind.fromToken(route)!!.wire, decoded.routeKind)
        }
        val zeroRoute = NativeProfileDocument.from("6.6.118-test", "select_stack", null) { null }
            .toBinary()
            .copyOf()
            .also {
                it[10] = 0
                it[11] = 0
            }
        assertNull(NativeProfileDocument.fromBinary(zeroRoute))
        val unknownRoute = NativeProfileDocument.from("6.6.118-test", "select_stack", null) { null }
            .toBinary()
            .copyOf()
            .also { it[10] = 99 }
        assertNull(NativeProfileDocument.fromBinary(unknownRoute))

        val otherBackend = dirtyBytes.copyOf().also {
            it[8] = 2
            it[9] = 0
        }
        val decodedOther = requireNotNull(NativeProfileDocument.fromBinary(otherBackend))
        assertEquals(2u.toUShort(), decodedOther.backendKind)
        assertEquals(0u, decodedOther.routeKind)
    }

    @Test
    fun `ProfileExporter emits DirtyWrap header and exact backend section`() {
        val root = File(
            System.getProperty("java.io.tmpdir"),
            "lsprivilege-dirtywrap-export-${System.nanoTime()}",
        ).canonicalFile
        val src = File(root, "profiles")
        val out = File(File(root, "build"), "kernel-profiles")
        try {
            src.mkdirs()
            File(src, "index.conf").writeText(
                """
                schema_version = 2
                profiles = []
                strategies = [
                  { id = "dirtywrap-test", file = "dirtywrap-test.conf" }
                ]
                """.trimIndent(),
            )
            File(src, "dirtywrap-test.conf").writeText(strategyText)

            ProfileExporter.main(arrayOf(src.path, out.path, out.path))

            val file = File(out, "dirtywrap-test.bin")
            assertTrue(file.isFile)
            val bytes = file.readBytes()
            assertEquals(0x0D000721L, readU32(bytes, 0))
            assertEquals(2, readU16(bytes, 4))
            assertEquals(2, readU16(bytes, 6))
            assertEquals(3, readU16(bytes, 8))
            assertEquals(0, readU16(bytes, 10))

            val rawSections = sections(bytes)
            assertEquals(
                listOf("meta", "execution.handoff", "backend.cve_2026_145930"),
                rawSections.map { it.name },
            )
            assertTrue(rawSections.none { it.name.startsWith("route.") })
            assertEquals(
                listOf(
                    "trigger_timeout_ms" to 1500L,
                    "helper_timeout_ms" to 2000L,
                ),
                rawSections.first { it.name == "backend.cve_2026_145930" }.entries,
            )

            val decoded = requireNotNull(NativeProfileDocument.fromBinary(bytes))
            assertEquals("dirtywrap-test", decoded.release)
            assertEquals(2u.toUShort(), decoded.frontendKind)
            assertEquals(3u.toUShort(), decoded.backendKind)
            assertEquals(0u, decoded.routeKind)
            assertEquals(
                listOf(
                    "trigger_timeout_ms" to 1500uL,
                    "helper_timeout_ms" to 2000uL,
                ),
                decoded.extraSections.single().entries,
            )
        } finally {
            root.deleteRecursively()
        }
    }

    @Test
    fun `ProfileExporter uses exact uname release for exact strategies`() {
        val root = File(
            System.getProperty("java.io.tmpdir"),
            "lsprivilege-dirtywrap-exact-export-${System.nanoTime()}",
        ).canonicalFile
        val src = File(root, "profiles")
        val out = File(File(root, "build"), "kernel-profiles")
        val id = "dirtywrap-exact-test"
        val uname = "6.6.144-android15-8-g93e223c276e7-abogki500782043-4k"
        try {
            src.mkdirs()
            File(src, "index.conf").writeText(
                """
                schema_version = 1
                profiles = []
                strategies = [
                  { id = "$id", file = "$id.conf" }
                ]
                """.trimIndent(),
            )
            File(src, "$id.conf").writeText(
                """
                schema_version = 2
                id = "$id"
                title = "DirtyWrap exact"
                pipeline {
                  frontend = "umh_forward"
                  backend = "cve_2026_145930"
                }
                requires = [ "ktls_enabled" ]
                match {
                  uname_exact = "$uname"
                }
                strategy {
                  tier = "experimental"
                  priority = 10
                  auto_probe = false
                  stop_chain_on_dirty = true
                  recommend_shizuku = true
                }
                config {
                  trigger_timeout_ms = 30000
                  helper_timeout_ms = 2000
                }
                execution {
                  handoff {
                    pre_dispatch_settle_ms = 0
                    module_poll_attempts = 30
                    module_poll_interval_ms = 100
                    enforce_poll_attempts = 200
                    enforce_poll_interval_ms = 100
                  }
                }
                """.trimIndent(),
            )

            ProfileExporter.main(arrayOf(src.path, out.path, out.path))

            val file = File(out, "$id.bin")
            assertTrue(file.isFile)
            val bytes = file.readBytes()
            val decoded = requireNotNull(NativeProfileDocument.fromBinary(bytes))
            assertEquals(uname, decoded.release)
            assertEquals(1u, decoded.recommendShizuku)
            assertEquals(2u.toUShort(), decoded.frontendKind)
            assertEquals(3u.toUShort(), decoded.backendKind)
            assertEquals(0u, decoded.routeKind)
            assertEquals(
                listOf(
                    "trigger_timeout_ms" to 30000uL,
                    "helper_timeout_ms" to 2000uL,
                ),
                decoded.extraSections.single().entries,
            )

            val parsed = requireNotNull(
                HoconSupport.parseValue(File(src, "$id.conf").readText()).asValueMap(),
            )
            val descriptor = requireNotNull(
                SchemaNormalizer.parse(parsed, StrategySource.BUILTIN_GENERIC, "$id.conf"),
            )
            assertEquals(id, descriptor.id)
            assertEquals(uname, descriptor.match.unameExact)
        } finally {
            root.deleteRecursively()
        }
    }

    @Test
    fun `ProfileExporter uses id placeholder release for range strategies`() {
        val root = File(
            System.getProperty("java.io.tmpdir"),
            "lsprivilege-dirtywrap-range-export-${System.nanoTime()}",
        ).canonicalFile
        val src = File(root, "profiles")
        val out = File(File(root, "build"), "kernel-profiles")
        val id = "dirtywrap-default"
        try {
            src.mkdirs()
            File(src, "index.conf").writeText(
                """
                schema_version = 1
                profiles = []
                strategies = [
                  { id = "$id", file = "$id.conf" }
                ]
                """.trimIndent(),
            )
            File(src, "$id.conf").writeText(
                """
                schema_version = 2
                id = "$id"
                title = "DirtyWrap range"
                pipeline {
                  frontend = "umh_forward"
                  backend = "cve_2026_145930"
                }
                requires = [ "ktls_enabled" ]
                match {
                  kernels = [
                    { kmi = "android12-5.10", max = "5.10.276" }
                  ]
                }
                strategy {
                  tier = "experimental"
                  priority = 10
                  auto_probe = true
                  stop_chain_on_dirty = true
                  recommend_shizuku = true
                }
                config {
                  trigger_timeout_ms = 30000
                  helper_timeout_ms = 2000
                }
                execution {
                  handoff {
                    pre_dispatch_settle_ms = 0
                    module_poll_attempts = 30
                    module_poll_interval_ms = 100
                    enforce_poll_attempts = 200
                    enforce_poll_interval_ms = 100
                  }
                }
                """.trimIndent(),
            )

            ProfileExporter.main(arrayOf(src.path, out.path, out.path))

            val file = File(out, "$id.bin")
            assertTrue(file.isFile)
            val decoded = requireNotNull(NativeProfileDocument.fromBinary(file.readBytes()))
            assertEquals(id, decoded.release)
            assertEquals(1u, decoded.recommendShizuku)
            assertEquals(2u.toUShort(), decoded.frontendKind)
            assertEquals(3u.toUShort(), decoded.backendKind)
            assertEquals(0u, decoded.routeKind)
            assertEquals(0u, decoded.fallbackRoute)
            assertEquals(
                listOf(
                    "trigger_timeout_ms" to 30000uL,
                    "helper_timeout_ms" to 2000uL,
                ),
                decoded.extraSections.single().entries,
            )

            val parsed = requireNotNull(
                HoconSupport.parseValue(File(src, "$id.conf").readText()).asValueMap(),
            )
            val descriptor = requireNotNull(
                SchemaNormalizer.parse(parsed, StrategySource.BUILTIN_GENERIC, "$id.conf"),
            )
            assertEquals(id, descriptor.id)
            assertNull(descriptor.match.unameExact)
            assertEquals(
                listOf(KernelRange("android12-5.10", max = "5.10.276")),
                descriptor.match.kernels,
            )
            assertTrue(descriptor.autoProbe)
        } finally {
            root.deleteRecursively()
        }
    }

    private fun readU16(bytes: ByteArray, offset: Int): Int =
        (bytes[offset].toInt() and 0xff) or ((bytes[offset + 1].toInt() and 0xff) shl 8)

    private fun readU32(bytes: ByteArray, offset: Int): Long =
        (0 until 4).fold(0L) { acc, i ->
            acc or ((bytes[offset + i].toLong() and 0xff) shl (8 * i))
        }

    private fun readLong(bytes: ByteArray, offset: Int): Long =
        (0 until 8).fold(0L) { acc, i ->
            acc or ((bytes[offset + i].toLong() and 0xff) shl (8 * i))
        }

    private data class RawSection(val name: String, val entries: List<Pair<String, Long>>)

    private fun sections(bytes: ByteArray): List<RawSection> {
        var p = 16 + readU16(bytes, 12)
        val count = readU16(bytes, p)
        p += 2
        val out = mutableListOf<RawSection>()
        repeat(count) {
            val nameLength = bytes[p++].toInt() and 0xff
            val name = String(bytes, p, nameLength, Charsets.UTF_8)
            p += nameLength
            val entryCount = readU32(bytes, p).toInt()
            p += 4
            val entries = mutableListOf<Pair<String, Long>>()
            repeat(entryCount) {
                val keyLength = bytes[p++].toInt() and 0xff
                val key = String(bytes, p, keyLength, Charsets.UTF_8)
                p += keyLength
                entries += key to readLong(bytes, p)
                p += 8
            }
            out += RawSection(name, entries)
        }
        return out
    }

    private fun ByteArray.lastIndexOfSubsequence(needle: ByteArray): Int {
        outer@ for (i in size - needle.size downTo 0) {
            for (j in needle.indices) {
                if (this[i + j] != needle[j]) continue@outer
            }
            return i
        }
        return -1
    }
}
