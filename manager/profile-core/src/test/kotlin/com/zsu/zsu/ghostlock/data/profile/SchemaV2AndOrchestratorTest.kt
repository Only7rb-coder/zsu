package com.zsu.zsu.ghostlock.data.profile

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import com.zsu.zsu.ghostlock.data.HoconSupport
import com.zsu.zsu.ghostlock.data.NativeProfileDocument
import com.zsu.zsu.ghostlock.data.asValueMap
import com.zsu.zsu.ghostlock.data.valueMapOf
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.FrontendKind

class SchemaV2AndOrchestratorTest {
    @Test
    fun `DeviceFacts parses kernel version and GKI KMI`() {
        val facts = DeviceFacts(
            unameRelease = "6.6.118-android15-8-g93e223c276e7-abogki500782043-4k",
            sdkInt = 35,
            securityPatch = "2026-05-01",
            brand = "OnePlus",
        )
        assertEquals(KernelVersion(6, 6, 118), facts.kernelVersion)
        assertEquals("android15-6.6", facts.kmi)
    }

    @Test
    fun `schema v2 requires list validates tokens and rejects malformed entries`() {
        fun profile(requires: Any?) = valueMapOf(
            "schema_version" to 2,
            "id" to "requires-test",
            "pipeline" to valueMapOf(
                "frontend" to FrontendKind.UmhForward.token,
                "backend" to BackendKind.Cve2026_64560.token,
            ),
            "requires" to requires,
            "config" to valueMapOf("max_attempts" to 1L),
        )

        assertEquals(
            emptyList<ConfigError>(),
            ProfileResolver.validateMerged(profile(listOf("ktls_enabled")), null, null),
        )
        val omitted = profile(listOf("ktls_enabled")).apply { remove("requires") }
        assertEquals(emptyList<ConfigError>(), ProfileResolver.validateMerged(omitted, null, null))

        val notList = ProfileResolver.validateMerged(profile("ktls_enabled"), null, null)
        assertTrue(notList.any { it.fieldPath == "requires" })

        val nonString = ProfileResolver.validateMerged(profile(listOf(1, "ktls_enabled")), null, null)
        assertTrue(nonString.any { it.fieldPath == "requires[0]" })

        val unknown = ProfileResolver.validateMerged(profile(listOf("nope")), null, null)
        assertTrue(unknown.any { it.fieldPath == "requires[0]" && it.message.contains("nope") })

        val parsed = requireNotNull(
            SchemaNormalizer.parse(
                profile(listOf("ktls_enabled", "nope")),
                StrategySource.BUILTIN_GENERIC,
                "requires.conf",
            ),
        )
        assertEquals(setOf(StrategyRequirement.KTLS_ENABLED), parsed.requirements)
    }

    @Test
    fun `SchemaNormalizer parses schema v2 generic strategy without hardcoded release`() {
        val text = """
            schema_version = 2
            id = "generic-64560-kmi"
            title = "Generic 64560 (6.1–6.12)"
            pipeline {
              frontend = "umh_forward"
              backend = "cve_2026_64560"
            }
            requires = [ "ktls_enabled" ]
            match {
              kernels = [
                { kmi = "android14-6.1", min = "6.1.0", max = "6.1.194" }
                { kmi = "android15-6.6", min = "6.6.0", max = "6.6.164" }
                { kmi = "android16-6.12", min = "6.12.0", max = "6.12.121" }
              ]
              security_patch_max = "2026-08-01"
              exclude_brands = ["BlockedBrand"]
            }
            strategy {
              tier = "generic"
              priority = 60
              auto_probe = true
              stop_chain_on_dirty = true
            }
            config {
              max_attempts = 4
              dry_run = false
            }
            execution {
              handoff {
                module_poll_attempts = 20
              }
            }
        """.trimIndent()
        val map = requireNotNull(HoconSupport.parseValue(text).asValueMap())
        val desc = requireNotNull(SchemaNormalizer.parse(map, StrategySource.BUILTIN_GENERIC, "generic.conf"))
        assertEquals(2, desc.schemaVersion)
        assertEquals("generic-64560-kmi", desc.id)
        assertEquals(FrontendKind.UmhForward, desc.frontend)
        assertEquals(BackendKind.Cve2026_64560, desc.backend)
        assertEquals(StrategyTier.GENERIC, desc.tier)
        assertEquals(60, desc.priority)
        assertTrue(desc.autoProbe)
        assertTrue(desc.stopChainOnDirty)
        assertEquals(
            listOf(
                KernelRange("android14-6.1", "6.1.0", "6.1.194"),
                KernelRange("android15-6.6", "6.6.0", "6.6.164"),
                KernelRange("android16-6.12", "6.12.0", "6.12.121"),
            ),
            desc.match.kernels,
        )
        assertEquals("2026-08-01", desc.match.securityPatchMax)
        assertEquals(listOf("BlockedBrand"), desc.match.excludeBrands)
        assertEquals(setOf(StrategyRequirement.KTLS_ENABLED), desc.requirements)

        // Non-43499 v2 strategy validates cleanly without task_struct / cred / offset.
        assertEquals(emptyList<ConfigError>(), ProfileResolver.validateMerged(map, null, null))

        val goodDevice = DeviceFacts(
            unameRelease = "6.6.89-android15-8-g123456-4k",
            sdkInt = 35,
            securityPatch = "2026-06-01",
            brand = "Pixel",
        )
        assertTrue(desc.match.evaluate(goodDevice) is MatchOutcome.Matched)

        val patchedDevice = goodDevice.copy(securityPatch = "2026-09-01")
        assertTrue(desc.match.evaluate(patchedDevice) is MatchOutcome.Rejected)

        val blockedBrand = goodDevice.copy(brand = "blockedbrand")
        assertTrue(desc.match.evaluate(blockedBrand) is MatchOutcome.Rejected)

        // PRIV1 v2 round-trip preserves non-43499 frontend/backend header ids and backend.* section.
        val doc = NativeProfileDocument.fromStrategy(
            descriptor = desc,
            runtimeRelease = goodDevice.unameRelease,
            resolvedProfile = map,
        ) { path -> ProfileResolver.nativeValue(map, null, null, path) }
        val decoded = requireNotNull(NativeProfileDocument.fromBinary(doc.toBinary()))
        assertEquals(goodDevice.unameRelease, decoded.release)
        assertEquals(FrontendKind.UmhForward.wire.toUShort(), decoded.frontendKind)
        assertEquals(BackendKind.Cve2026_64560.wire.toUShort(), decoded.backendKind)
        val backendSec = decoded.extraSections.firstOrNull { it.name == "backend.cve_2026_64560" }
        assertNotNull(backendSec)
        assertEquals(4uL, backendSec!!.entries.toMap()["max_attempts"])
        assertEquals(0uL, backendSec.entries.toMap()["dry_run"])
    }

    @Test
    fun `Range strategy enforces per-KMI inclusive bounds and optional min`() {
        val text = """
            schema_version = 2
            id = "dirtywrap-range-test"
            title = "DirtyWrap range test"
            pipeline {
              frontend = "umh_forward"
              backend = "cve_2026_145930"
            }
            requires = [ "ktls_enabled" ]
            match {
              kernels = [
                { kmi = "android15-6.6", max = "6.6.164" }
                { kmi = "android15-6.6", min = "6.6.200", max = "6.6.210" }
                { kmi = "android14-6.1", min = "6.1.100", max = "6.1.194" }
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
        """.trimIndent()
        val map = requireNotNull(HoconSupport.parseValue(text).asValueMap())
        val desc = requireNotNull(
            SchemaNormalizer.parse(map, StrategySource.BUILTIN_GENERIC, "range.conf"),
        )
        assertEquals(emptyList<ConfigError>(), ProfileResolver.validateMerged(map, null, null))
        assertNull(desc.match.unameExact)
        assertEquals(
            listOf(
                KernelRange("android15-6.6", max = "6.6.164"),
                KernelRange("android15-6.6", "6.6.200", "6.6.210"),
                KernelRange("android14-6.1", "6.1.100", "6.1.194"),
            ),
            desc.match.kernels,
        )
        assertEquals(StrategyTier.EXPERIMENTAL, desc.tier)
        assertTrue(desc.autoProbe)

        fun facts(
            release: String,
            securityPatch: String = "2026-06-01",
            ktlsEnabled: Boolean = true,
        ) = DeviceFacts(
            unameRelease = release,
            sdkInt = 35,
            securityPatch = securityPatch,
            brand = "Pixel",
            satisfiedRequirements = if (ktlsEnabled) StrategyRequirement.KTLS_ENABLED.bit else 0uL,
        )

        // Omitted min accepts low sublevels; max is inclusive.
        for (release in listOf(
            "6.6.0-android15-8-g000000000000-ab00000000-4k",
            "6.6.164-android15-8-g000000000000-ab00000000-4k",
            // Same-KMI OR range.
            "6.6.200-android15-8-g000000000000-ab00000000-4k",
            "6.6.205-android15-8-g000000000000-ab00000000-4k",
            "6.6.210-android15-8-g000000000000-ab00000000-4k",
            // Explicit min/max inclusive bounds.
            "6.1.100-android14-11-g000000000000-ab00000000-4k",
            "6.1.194-android14-11-g000000000000-ab00000000-4k",
        )) {
            assertTrue(
                "$release should match",
                desc.match.evaluate(facts(release)) is MatchOutcome.Matched,
            )
        }

        for (release in listOf(
            // max+1
            "6.6.165-android15-8-g000000000000-ab00000000-4k",
            // Gap between same-KMI OR ranges and second range max+1.
            "6.6.180-android15-8-g000000000000-ab00000000-4k",
            "6.6.211-android15-8-g000000000000-ab00000000-4k",
            // Explicit min-1 and max+1.
            "6.1.99-android14-11-g000000000000-ab00000000-4k",
            "6.1.195-android14-11-g000000000000-ab00000000-4k",
        )) {
            val rejected = desc.match.evaluate(facts(release))
            assertTrue("$release should be rejected", rejected is MatchOutcome.Rejected)
            assertTrue((rejected as MatchOutcome.Rejected).reason.contains("range"))
        }

        val wrongKmi = desc.match.evaluate(facts("6.6.164-android14-8-g000000000000-ab00000000-4k"))
        assertTrue(wrongKmi is MatchOutcome.Rejected)
        assertTrue((wrongKmi as MatchOutcome.Rejected).reason.contains("kmi"))

        // Unknown/non-GKI KMI and unparseable version reject when kernels are declared.
        val unknownKmi = desc.match.evaluate(facts("6.6.164-custom-build"))
        assertTrue(unknownKmi is MatchOutcome.Rejected)
        assertTrue((unknownKmi as MatchOutcome.Rejected).reason.contains("kmi"))
        val badVersion = desc.match.evaluate(facts("not-a-kernel"))
        assertTrue(badVersion is MatchOutcome.Rejected)

        for (patch in listOf("2020-01-01", "2099-12-31")) {
            assertTrue(
                "security patch $patch must not affect range matching",
                desc.match.evaluate(
                    facts("6.6.164-android15-8-g000000000000-ab00000000-4k", patch),
                ) is MatchOutcome.Matched,
            )
        }

        val matched = StrategyRanker.evaluateAll(
            listOf(desc),
            facts("6.6.164-android15-8-g000000000000-ab00000000-4k"),
        )
        // Experimental tier is included when autoProbe is the explicit opt-in.
        assertEquals(
            listOf(desc.id),
            StrategyRanker.buildQueue(matched).map { it.descriptor.id },
        )
        assertEquals(
            listOf(desc.id),
            StrategyRanker.buildQueue(matched, pinnedStrategyId = desc.id).map { it.descriptor.id },
        )

        val outOfRange = StrategyRanker.evaluateAll(
            listOf(desc),
            facts("6.6.165-android15-8-g000000000000-ab00000000-4k"),
        )
        assertTrue(StrategyRanker.buildQueue(outOfRange, pinnedStrategyId = desc.id).isEmpty())

        val noKtls = StrategyRanker.evaluateAll(
            listOf(desc),
            facts("6.6.164-android15-8-g000000000000-ab00000000-4k", ktlsEnabled = false),
        )
        val blocked = noKtls.single()
        assertFalse(blocked.isMatched)
        assertFalse(blocked.isRunnable)
        assertEquals(setOf(StrategyRequirement.KTLS_ENABLED), blocked.unmetRequirements)
        assertTrue(blocked.matchReason.contains("ktls_enabled"))
        assertTrue(StrategyRanker.buildQueue(noKtls).isEmpty())
        assertTrue(StrategyRanker.buildQueue(noKtls, pinnedStrategyId = desc.id).isEmpty())
    }

    @Test
    fun `Match rule counts declared constraints and keeps blank SPL non-rejecting`() {
        val splOnly = StrategyMatchRule(securityPatchMax = "2026-08-01")
        val release = "6.6.164-android15-8-g000000000000-ab00000000-4k"
        assertTrue(
            "blank SPL must not reject a declared rule",
            splOnly.evaluate(DeviceFacts(release, securityPatch = "")) is MatchOutcome.Matched,
        )
        assertTrue(
            splOnly.evaluate(DeviceFacts(release, securityPatch = "2026-08-01")) is MatchOutcome.Matched,
        )
        val newer = splOnly.evaluate(DeviceFacts(release, securityPatch = "2026-08-02"))
        assertTrue(newer is MatchOutcome.Rejected)
        assertTrue((newer as MatchOutcome.Rejected).reason.contains("patch"))

        val kernelsOnly = StrategyMatchRule(
            kernels = listOf(KernelRange("android15-6.6", max = "6.6.164")),
        )
        assertTrue(
            kernelsOnly.evaluate(DeviceFacts(release, securityPatch = "")) is MatchOutcome.Matched,
        )

        val trulyEmpty = StrategyMatchRule().evaluate(DeviceFacts(release))
        assertTrue(trulyEmpty is MatchOutcome.Rejected)
        assertTrue((trulyEmpty as MatchOutcome.Rejected).reason.contains("empty"))
    }

    @Test
    fun `SchemaNormalizer no longer reads removed global match fields`() {
        val legacy = valueMapOf(
            "schema_version" to 2,
            "id" to "legacy-match",
            "match" to valueMapOf(
                "kmi" to listOf("android15-6.6"),
                "kernel_min" to "6.6.0",
                "kernel_max" to "6.6.164",
            ),
        )
        val desc = requireNotNull(
            SchemaNormalizer.parse(legacy, StrategySource.BUILTIN_GENERIC, "legacy.conf"),
        )
        assertTrue(desc.match.kernels.isEmpty())
        val rejected = desc.match.evaluate(DeviceFacts("6.6.164-android15-8-test-4k"))
        assertTrue(rejected is MatchOutcome.Rejected)
        assertTrue((rejected as MatchOutcome.Rejected).reason.contains("empty"))
    }

    @Test
    fun `StrategyRanker prioritizes lastSucceeded then source, tier, and priority`() {
        val facts = DeviceFacts("6.6.118-android15-8-test-4k", sdkInt = 35)
        fun mk(
            id: String,
            tier: StrategyTier,
            priority: Int,
            source: StrategySource,
            autoProbe: Boolean = true,
        ) = StrategyDescriptor(
            schemaVersion = 2,
            id = id,
            title = id,
            frontend = FrontendKind.RootChild,
            backend = BackendKind.Cve2026_43499,
            route = null,
            fallbackRoute = null,
            match = StrategyMatchRule(any = true),
            tier = tier,
            priority = priority,
            autoProbe = autoProbe,
            stopChainOnDirty = true,
            recommendShizuku = false,
            source = source,
        )

        val genericHigh = mk("gen-high", StrategyTier.GENERIC, 90, StrategySource.BUILTIN_GENERIC)
        val genericLow = mk("gen-low", StrategyTier.GENERIC, 10, StrategySource.BUILTIN_GENERIC)
        val exact = mk("exact", StrategyTier.EXACT_VERIFIED, 50, StrategySource.BUILTIN_EXACT)
        val expAuto = mk(
            "exp-auto", StrategyTier.EXPERIMENTAL, 999, StrategySource.BUILTIN_GENERIC,
            autoProbe = true,
        )
        val expPinnedOnly = mk(
            "exp-no-auto", StrategyTier.EXPERIMENTAL, 998, StrategySource.BUILTIN_GENERIC,
            autoProbe = false,
        )
        val genNoAuto = mk(
            "gen-no-auto", StrategyTier.GENERIC, 998, StrategySource.BUILTIN_GENERIC,
            autoProbe = false,
        )

        val evaluated = StrategyRanker.evaluateAll(
            descriptors = listOf(genericLow, expAuto, expPinnedOnly, genNoAuto, genericHigh, exact),
            facts = facts,
            lastSucceededId = "gen-low",
        )
        // autoProbe=true is the only opt-in: experimental is included, false is excluded.
        val queue = StrategyRanker.buildQueue(evaluated, pinnedStrategyId = null)
        assertEquals(
            listOf("gen-low", "exact", "gen-high", "exp-auto"),
            queue.map { it.descriptor.id },
        )

        // Pinning explicitly runs any runnable strategy alone, regardless of autoProbe.
        assertEquals(
            listOf("exp-no-auto"),
            StrategyRanker.buildQueue(evaluated, pinnedStrategyId = "exp-no-auto")
                .map { it.descriptor.id },
        )
        assertEquals(
            listOf("exp-auto"),
            StrategyRanker.buildQueue(evaluated, pinnedStrategyId = "exp-auto")
                .map { it.descriptor.id },
        )
    }

    @Test
    fun `ProbeOrchestrator advances on clean skip and halts immediately on dirty failure`() {
        fun candidate(id: String, stopOnDirty: Boolean = true) = StrategyCandidate(
            descriptor = StrategyDescriptor(
                schemaVersion = 2,
                id = id,
                title = id,
                frontend = FrontendKind.RootChild,
                backend = BackendKind.Cve2026_43499,
                route = null,
                fallbackRoute = null,
                match = StrategyMatchRule(any = true),
                tier = StrategyTier.GENERIC,
                priority = 50,
                autoProbe = true,
                stopChainOnDirty = stopOnDirty,
                recommendShizuku = false,
                source = StrategySource.BUILTIN_GENERIC,
            ),
            matchOutcome = MatchOutcome.Matched("any"),
        )

        val q1 = listOf(candidate("s1"), candidate("s2"), candidate("s3"))
        val resSuccess = ProbeOrchestrator.runQueue(q1) { c ->
            when (c.descriptor.id) {
                "s1" -> ProbeOutcome.CleanSkip("patched")
                "s2" -> ProbeOutcome.Succeeded
                else -> error("should not run s3 after s2 succeeded")
            }
        }
        assertEquals("s2", resSuccess.succeeded?.descriptor?.id)
        assertEquals(2, resSuccess.attempts.size)
        assertFalse(resSuccess.abortedDirty)

        val resDirty = ProbeOrchestrator.runQueue(q1) { c ->
            when (c.descriptor.id) {
                "s1" -> ProbeOutcome.CleanSkip("not vulnerable")
                "s2" -> ProbeOutcome.DirtyFailure(2, "race timeout")
                else -> error("must not run s3 after dirty failure on s2")
            }
        }
        assertNull(resDirty.succeeded)
        assertTrue(resDirty.abortedDirty)
        assertEquals(2, resDirty.attempts.size)
        assertEquals(2, resDirty.exitCode)

        val resCleanFailure = ProbeOrchestrator.runQueue(q1) { c ->
            when (c.descriptor.id) {
                "s1" -> ProbeOutcome.CleanFailure("recovered clean")
                "s2" -> ProbeOutcome.Succeeded
                else -> error("should not run s3 after s2 succeeded")
            }
        }
        assertEquals("s2", resCleanFailure.succeeded?.descriptor?.id)
        assertEquals(2, resCleanFailure.attempts.size)
        assertFalse(resCleanFailure.abortedDirty)
    }
}
