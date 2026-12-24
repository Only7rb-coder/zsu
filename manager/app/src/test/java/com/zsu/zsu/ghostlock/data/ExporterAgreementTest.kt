package com.zsu.zsu.ghostlock.data

import android.app.Application
import androidx.core.content.edit
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.component.FrontendKind
import com.zsu.zsu.ghostlock.data.profile.DeviceFacts
import com.zsu.zsu.ghostlock.data.profile.KernelRange
import com.zsu.zsu.ghostlock.data.profile.MatchOutcome
import com.zsu.zsu.ghostlock.data.profile.StrategyRequirement
import com.zsu.zsu.ghostlock.data.profile.StrategySource
import com.zsu.zsu.ghostlock.data.profile.StrategyTier
import com.zsu.zsu.ghostlock.domain.model.CpuPair
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File
import java.nio.file.Files

/**
 * Cross-checks the Gradle exporter output against the app's native documents.
 * Both share `:profile-core`. It asserts the exported set equals the index's
 * non-template entries, then compares each file byte-for-byte.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = android.app.Application::class)
class ExporterAgreementTest {
    private val context: Application = RuntimeEnvironment.getApplication()
    private val pair = CpuPair(primary = 0, consumer = 1)

    private data class DirtyWrapRange(
        val kmi: String,
        val max: String,
        val runtimeUname: String,
    )

    private val dirtyWrapId = "dirtywrap-default"
    private val dirtyWrapTitle = "DirtyWrap (experimental, not cold-device verified)"
    private val dirtyWrapRanges = listOf(
        DirtyWrapRange(
            kmi = "android12-5.10",
            max = "5.10.276",
            runtimeUname = "5.10.236-android12-9-00014-gb97c62c4e7d1-ab13436420",
        ),
        DirtyWrapRange(
            kmi = "android13-5.10",
            max = "5.10.276",
            runtimeUname = "5.10.236-android13-8-g0123456789ab-ab12345678",
        ),
        DirtyWrapRange(
            kmi = "android13-5.15",
            max = "5.15.227",
            runtimeUname = "5.15.167-android13-8-00017-gb1f32b310a30-ab12826353",
        ),
        DirtyWrapRange(
            kmi = "android14-5.15",
            max = "5.15.227",
            runtimeUname = "5.15.180-android14-8-g0123456789ab-ab12345678",
        ),
        DirtyWrapRange(
            kmi = "android14-6.1",
            max = "6.1.194",
            runtimeUname = "6.1.145-android14-11-g09f1c0074ad7-ab14226177",
        ),
        DirtyWrapRange(
            kmi = "android15-6.6",
            max = "6.6.164",
            runtimeUname = "6.6.144-android15-8-g93e223c276e7-abogki500782043-4k",
        ),
        DirtyWrapRange(
            kmi = "android16-6.12",
            max = "6.12.121",
            runtimeUname = "6.12.38-android16-5-g1d46253471dd-ab15048002-4k",
        ),
        DirtyWrapRange(
            kmi = "android17-6.18",
            max = "6.18.67",
            runtimeUname = "6.18.42-android17-8-g0123456789ab-ab12345678",
        ),
    )

    @Test
    fun `exporter output matches the app native documents`() = runBlocking {
        val exporterDir = File("../build/kernel-profiles")
        assertTrue(
            "exporter output missing; run :profile-core:exportKernelProfiles",
            exporterDir.isDirectory,
        )

        val index = HoconSupport.parseValue(
            AssetConfigLoader(context).load("kernel_profiles/index.conf"),
        ).asValueMap() ?: error("index.conf is not an object")
        val exactExpected = index["profiles"].asValueList().orEmpty()
            .mapNotNull { it.asValueMap() }
            .mapNotNull { it["release"] as? String }
            .filterNot { it.endsWith("-template") }
            .toSortedSet()
        val strategyExpected = index["strategies"].asValueList().orEmpty()
            .mapNotNull { it.asValueMap() }
            .mapNotNull { it["id"] as? String }
            .filter { it.isNotBlank() }
            .toSortedSet()
        val expected = (exactExpected + strategyExpected).toSortedSet()
        val actual = exporterDir.listFiles { file -> file.isFile && file.name.endsWith(".bin") }
            .orEmpty().map { it.name.removeSuffix(".bin") }.toSortedSet()
        assertEquals(
            "exported set must match index profiles and strategies (excluding templates)",
            expected,
            actual,
        )

        val root = Files.createTempDirectory("exporter-agreement").toFile()
        try {
            val controller = AndroidProfileConfigController(
                context = context,
                filesDir = root,
                userProfiles = UserProfileStore(
                    directory = root.resolve("user_profiles"),
                    assetLoader = AssetConfigLoader(context),
                ),
                preferences = context.getSharedPreferences("exporter-agreement", 0)
                    .also { it.edit().clear().commit() },
            )
            for (release in exactExpected) {
                val appBytes = controller.nativeDocument(controller.load(release, pair))
                assertNotNull("$release: app has no native document", appBytes)
                assertArrayEquals(
                    "$release: exporter differs from the app",
                    appBytes,
                    File(exporterDir, "$release.bin").readBytes(),
                )
            }
            val strategies = BuiltinProfileCatalog(context).strategyDescriptors()
                .filter { it.source == StrategySource.BUILTIN_GENERIC }
                .associateBy { it.id }
            for (id in strategyExpected) {
                val descriptor = strategies[id]
                assertNotNull("$id: strategy descriptor missing from index", descriptor)
                val runtimeRelease = descriptor!!.match.unameExact ?: id
                val config = controller.loadStrategy(descriptor, runtimeRelease, pair = null)
                assertTrue("$id: strategy did not resolve", config.hasProfile)
                assertEquals(
                    "$id: invalid fields ${config.invalidPaths}",
                    emptySet<String>(),
                    config.invalidPaths,
                )
                val appBytes = controller.nativeDocument(config)
                assertNotNull("$id: app has no native document", appBytes)
                assertArrayEquals(
                    "$id: exporter differs from the app",
                    appBytes,
                    File(exporterDir, "$id.bin").readBytes(),
                )
            }
        } finally {
            root.deleteRecursively()
        }
    }

    @Test
    fun `bundled DirtyWrap strategy matches metadata and exports cleanly`() {
        val descriptors = BuiltinProfileCatalog(context).strategyDescriptors()
            .filter { it.backend == BackendKind.Cve2026_145930 }
            .associateBy { it.id }
        assertEquals(setOf(dirtyWrapId), descriptors.keys)

        val root = Files.createTempDirectory("dirtywrap-range-agreement").toFile()
        try {
            val controller = AndroidProfileConfigController(
                context = context,
                filesDir = root,
                userProfiles = UserProfileStore(
                    directory = root.resolve("user_profiles"),
                    assetLoader = AssetConfigLoader(context),
                ),
                preferences = context.getSharedPreferences("dirtywrap-range-agreement", 0)
                    .also { it.edit().clear().commit() },
            )
            val descriptor = requireNotNull(descriptors[dirtyWrapId]) {
                "$dirtyWrapId: bundled DirtyWrap strategy missing"
            }
            assertEquals(2, descriptor.schemaVersion)
            assertEquals(dirtyWrapTitle, descriptor.title)
            assertEquals(FrontendKind.UmhForward, descriptor.frontend)
            assertEquals(BackendKind.Cve2026_145930, descriptor.backend)
            assertNull(descriptor.route)
            assertNull(descriptor.fallbackRoute)
            assertNull(descriptor.match.unameExact)
            assertEquals(
                dirtyWrapRanges.map { KernelRange(it.kmi, max = it.max) },
                descriptor.match.kernels,
            )
            assertTrue(descriptor.match.kernels.all { it.min == null })
            assertNull(descriptor.match.sdkMin)
            assertNull(descriptor.match.sdkMax)
            assertNull(descriptor.match.securityPatchMax)
            assertTrue(descriptor.match.excludeBrands.isEmpty())
            assertFalse(descriptor.match.any)
            assertEquals(StrategyTier.EXPERIMENTAL, descriptor.tier)
            assertEquals(10, descriptor.priority)
            assertTrue(descriptor.autoProbe)
            assertTrue(descriptor.stopChainOnDirty)
            assertTrue(descriptor.recommendShizuku)
            assertEquals(setOf(StrategyRequirement.KTLS_ENABLED), descriptor.requirements)
            for (case in dirtyWrapRanges) {
                assertTrue(
                    "${case.kmi}: runtime sample uname did not match",
                    descriptor.match.evaluate(DeviceFacts(case.runtimeUname)) is MatchOutcome.Matched,
                )
            }

            val bytes = File("../build/kernel-profiles/${descriptor.id}.bin").readBytes()
            val decoded = requireNotNull(NativeProfileDocument.fromBinary(bytes))
            assertEquals(dirtyWrapId, decoded.release)
            assertEquals(2u.toUShort(), decoded.frontendKind)
            assertEquals(3u.toUShort(), decoded.backendKind)
            assertEquals(0u, decoded.routeKind)
            assertEquals(0u, decoded.fallbackRoute)
            assertEquals(1u, decoded.recommendShizuku)
            assertTrue(decoded.extraSections.none { it.name.startsWith("route.") })
            assertEquals(0u, decoded.execution.handoffPreDispatchSettleMs)
            assertEquals(30u, decoded.execution.handoffModulePollAttempts)
            assertEquals(100u, decoded.execution.handoffModulePollIntervalMs)
            assertEquals(200u, decoded.execution.handoffEnforcePollAttempts)
            assertEquals(100u, decoded.execution.handoffEnforcePollIntervalMs)
            val section = decoded.extraSections.single()
            assertEquals("backend.cve_2026_145930", section.name)
            assertEquals(
                listOf(
                    "trigger_timeout_ms" to 30000uL,
                    "helper_timeout_ms" to 2000uL,
                ),
                section.entries,
            )

            for (case in dirtyWrapRanges) {
                val runtime = controller.loadStrategy(descriptor, case.runtimeUname, pair = null)
                assertTrue("${case.kmi}: runtime strategy did not resolve", runtime.hasProfile)
                assertEquals(
                    "${case.kmi}: invalid runtime fields ${runtime.invalidPaths}",
                    emptySet<String>(),
                    runtime.invalidPaths,
                )
                val runtimeBytes = controller.nativeDocument(runtime)
                assertNotNull("${case.kmi}: runtime has no native document", runtimeBytes)
                val runtimeDecoded = requireNotNull(NativeProfileDocument.fromBinary(runtimeBytes!!))
                assertEquals(case.runtimeUname, runtimeDecoded.release)
                assertEquals(2u.toUShort(), runtimeDecoded.frontendKind)
                assertEquals(3u.toUShort(), runtimeDecoded.backendKind)
                assertEquals(0u, runtimeDecoded.routeKind)
                assertEquals(0u, runtimeDecoded.fallbackRoute)
                assertEquals(1u, runtimeDecoded.recommendShizuku)
                assertTrue(runtimeDecoded.extraSections.none { it.name.startsWith("route.") })
                assertEquals(
                    listOf(
                        "trigger_timeout_ms" to 30000uL,
                        "helper_timeout_ms" to 2000uL,
                    ),
                    runtimeDecoded.extraSections.single().entries,
                )
            }
        } finally {
            root.deleteRecursively()
        }
    }
}
