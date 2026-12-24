package com.zsu.zsu.ghostlock.data

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.profile.DirtyWrapModuleCatalog
import com.zsu.zsu.ghostlock.data.profile.WireSection
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.nio.file.Files
import java.nio.file.attribute.PosixFilePermission
import java.nio.file.attribute.PosixFilePermissions

class DirtyWrapArtifactStagerTest {
    private data class ReleaseCase(val kmi: String, val release: String) {
        val moduleName: String get() = "dirtywrap-$kmi.ko"
        val moduleAsset: String get() = "dirtywrap/$moduleName"
    }

    private val releases = listOf(
        ReleaseCase(
            "android12-5.10",
            "5.10.236-android12-9-00014-gb97c62c4e7d1-ab13436420",
        ),
        ReleaseCase(
            "android13-5.10",
            "5.10.236-android13-8-g0123456789ab-ab12345678",
        ),
        ReleaseCase(
            "android13-5.15",
            "5.15.167-android13-8-00017-gb1f32b310a30-ab12826353",
        ),
        ReleaseCase(
            "android14-5.15",
            "5.15.180-android14-8-g0123456789ab-ab12345678",
        ),
        ReleaseCase(
            "android14-6.1",
            "6.1.145-android14-11-g09f1c0074ad7-ab14226177",
        ),
        ReleaseCase(
            "android15-6.6",
            "6.6.144-android15-8-g93e223c276e7-abogki500782043-4k",
        ),
        ReleaseCase(
            "android16-6.12",
            "6.12.38-android16-5-g1d46253471dd-ab15048002-4k",
        ),
        ReleaseCase(
            "android17-6.18",
            "6.18.42-android17-8-g0123456789ab-ab12345678",
        ),
    )

    private val defaultRelease = "6.6.144-android15-8-g93e223c276e7-abogki500782043-4k"
    private val helperAsset = "dirtywrap/dirtywrap-crash-dump-helper"
    private val moduleAsset = "dirtywrap/dirtywrap-android15-6.6.ko"
    private val helperName = "dirtywrap-crash-dump-helper"
    private val moduleName = "dirtywrap-android15-6.6.ko"
    private val helperBytes = byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), 1, 2, 3)
    private val moduleBytes = ByteArray(4096) { (it % 251).toByte() }

    private fun dirtyWrapBlob(release: String = defaultRelease): ByteArray =
        NativeProfileDocument.from(release, null, null) { null }
            .copy(
                frontendKind = 2u.toUShort(),
                backendKind = BackendKind.Cve2026_145930.wire.toUShort(),
                extraSections = listOf(
                    WireSection(
                        "backend.cve_2026_145930",
                        listOf(
                            "trigger_timeout_ms" to 1500uL,
                            "helper_timeout_ms" to 2000uL,
                        ),
                    ),
                ),
            )
            .toBinary()

    private fun cve202643499Blob(): ByteArray =
        NativeProfileDocument.from("6.6.118-test", "select_stack", null) { null }
            .copy(
                frontendKind = 1u.toUShort(),
                backendKind = BackendKind.Cve2026_43499.wire.toUShort(),
            )
            .toBinary()

    private fun stager(
        assets: Map<String, ByteArray>,
        opened: MutableList<String> = mutableListOf(),
    ) = DirtyWrapArtifactStager { path ->
        opened += path
        assets[path]?.let(::ByteArrayInputStream)
    }

    private fun withWorkDir(block: (File, File) -> Unit) {
        val root = Files.createTempDirectory("dirtywrap-stager-test").toFile()
        val workDir = File(root, "work").apply { assertTrue(mkdirs()) }
        try {
            block(root, workDir)
        } finally {
            root.deleteRecursively()
        }
    }

    private fun assertOnlyFiles(workDir: File, vararg expected: String) {
        val names = workDir.listFiles()?.map { it.name }?.sorted().orEmpty()
        assertEquals(expected.sorted(), names)
    }

    @Test
    fun `successful staging writes helper and module from PRIV1`() = withWorkDir { _, workDir ->
        val opened = mutableListOf<String>()
        val stager = stager(
            mapOf(helperAsset to helperBytes, moduleAsset to moduleBytes),
            opened,
        )
        assertTrue(stager.stageIfNeeded(workDir, dirtyWrapBlob()))
        assertEquals(listOf(helperAsset, moduleAsset), opened)
        assertArrayEquals(helperBytes, File(workDir, helperName).readBytes())
        assertArrayEquals(moduleBytes, File(workDir, moduleName).readBytes())
        assertOnlyFiles(workDir, helperName, moduleName)

        val path = workDir.toPath()
        if (path.fileSystem.supportedFileAttributeViews().contains("posix")) {
            val expected = PosixFilePermissions.fromString("rw-------")
            for (name in listOf(helperName, moduleName)) {
                val perms = Files.getPosixFilePermissions(File(workDir, name).toPath())
                assertEquals(expected, perms)
                assertFalse(PosixFilePermission.OWNER_EXECUTE in perms)
            }
        }
    }

    @Test
    fun `missing helper asset fails with source build command and no writes`() = withWorkDir { _, workDir ->
        val stager = stager(mapOf(moduleAsset to moduleBytes))
        val error = assertThrows(DirtyWrapArtifactException::class.java) {
            stager.stageIfNeeded(workDir, dirtyWrapBlob())
        }
        assertTrue(error.message.orEmpty().contains("python3 build.py userspace"))
        assertTrue(error.message.orEmpty().contains("python3 build.py apk"))
        assertOnlyFiles(workDir)
    }

    @Test
    fun `missing module asset fails with source build command and no partial helper`() = withWorkDir { _, workDir ->
        val stager = stager(mapOf(helperAsset to helperBytes))
        val error = assertThrows(DirtyWrapArtifactException::class.java) {
            stager.stageIfNeeded(workDir, BackendKind.Cve2026_145930, dirtyWrapBlob())
        }
        assertTrue(error.message.orEmpty().contains("python3 build.py kernel --kmi"))
        assertTrue(error.message.orEmpty().contains("--kmi android15-6.6"))
        assertOnlyFiles(workDir)
    }

    @Test
    fun `oversized helper asset fails and cleans up temp`() = withWorkDir { _, workDir ->
        val oversized = helperMaxBytes() + 1L
        val stager = DirtyWrapArtifactStager { path ->
            when (path) {
                helperAsset -> ZeroInputStream(oversized)
                moduleAsset -> ByteArrayInputStream(moduleBytes)
                else -> null
            }
        }
        val error = assertThrows(DirtyWrapArtifactException::class.java) {
            stager.stageIfNeeded(workDir, BackendKind.Cve2026_145930, dirtyWrapBlob())
        }
        assertTrue(error.message.orEmpty().contains("exceeds"))
        assertOnlyFiles(workDir)
    }

    @Test
    fun `mid-stream failure preserves existing target and removes temp`() = withWorkDir { _, workDir ->
        val existing = File(workDir, helperName).apply { writeText("previous") }
        val stager = DirtyWrapArtifactStager { path ->
            when (path) {
                helperAsset -> FailingInputStream(byteArrayOf(1, 2, 3, 4), IOException("disk glitch"))
                moduleAsset -> ByteArrayInputStream(moduleBytes)
                else -> null
            }
        }
        val error = assertThrows(IOException::class.java) {
            stager.stageIfNeeded(workDir, BackendKind.Cve2026_145930, dirtyWrapBlob())
        }
        assertEquals("disk glitch", error.message)
        assertEquals("previous", existing.readText())
        assertOnlyFiles(workDir, helperName)
    }

    @Test
    fun `repeat staging replaces both artifacts without leftovers`() = withWorkDir { _, workDir ->
        stager(mapOf(helperAsset to helperBytes, moduleAsset to moduleBytes)).stage(workDir, defaultRelease)
        val updatedHelper = helperBytes + byteArrayOf(9, 8, 7)
        val updatedModule = moduleBytes.reversedArray()
        stager(mapOf(helperAsset to updatedHelper, moduleAsset to updatedModule))
            .stage(workDir, defaultRelease)

        assertArrayEquals(updatedHelper, File(workDir, helperName).readBytes())
        assertArrayEquals(updatedModule, File(workDir, moduleName).readBytes())
        assertOnlyFiles(workDir, helperName, moduleName)
    }

    @Test
    fun `non-DirtyWrap backends open no assets and write nothing`() = withWorkDir { _, workDir ->
        val opened = mutableListOf<String>()
        val stager = stager(
            mapOf(helperAsset to helperBytes, moduleAsset to moduleBytes),
            opened,
        )
        assertFalse(stager.stageIfNeeded(workDir, BackendKind.Cve2026_43499, dirtyWrapBlob()))
        assertFalse(stager.stageIfNeeded(workDir, cve202643499Blob()))
        assertTrue(opened.isEmpty())
        assertOnlyFiles(workDir)
    }

    @Test
    fun `all eight KMIs select matching module assets from actual uname releases`() {
        for (case in releases) {
            assertEquals(DirtyWrapModuleCatalog.filenameFor(case.kmi), case.moduleName)
            withWorkDir { _, workDir ->
                val opened = mutableListOf<String>()
                val stager = stager(
                    mapOf(helperAsset to helperBytes, case.moduleAsset to moduleBytes),
                    opened,
                )
                assertTrue(
                    stager.stageIfNeeded(
                        workDir,
                        BackendKind.Cve2026_145930,
                        dirtyWrapBlob(case.release),
                    ),
                )
                assertEquals(listOf(helperAsset, case.moduleAsset), opened)
                assertArrayEquals(helperBytes, File(workDir, helperName).readBytes())
                assertArrayEquals(moduleBytes, File(workDir, case.moduleName).readBytes())
                assertOnlyFiles(workDir, helperName, case.moduleName)
            }
        }
    }

    @Test
    fun `missing module asset hints the selected KMI for every release`() {
        for (case in releases) {
            withWorkDir { _, workDir ->
                val stager = stager(mapOf(helperAsset to helperBytes))
                val error = assertThrows(DirtyWrapArtifactException::class.java) {
                    stager.stageIfNeeded(
                        workDir,
                        BackendKind.Cve2026_145930,
                        dirtyWrapBlob(case.release),
                    )
                }
                val message = error.message.orEmpty()
                assertTrue(message.contains("missing DirtyWrap asset '${case.moduleAsset}'"))
                assertTrue(message.contains("python3 build.py kernel --kmi ${case.kmi}"))
                assertOnlyFiles(workDir)
            }
        }
    }

    @Test
    fun `unknown malformed and unavailable releases fail before staging`() = withWorkDir { _, workDir ->
        val opened = mutableListOf<String>()
        val stager = stager(
            mapOf(helperAsset to helperBytes, moduleAsset to moduleBytes),
            opened,
        )
        val unknown = assertThrows(DirtyWrapArtifactException::class.java) {
            stager.stageIfNeeded(
                workDir,
                BackendKind.Cve2026_145930,
                dirtyWrapBlob("5.4.200-android11-8-g000000000000-ab00000000"),
            )
        }
        assertTrue(unknown.message.orEmpty().contains("unsupported DirtyWrap KMI 'android11-5.4'"))
        assertTrue(unknown.message.orEmpty().contains("python3 build.py kernel --kmi"))
        assertTrue(unknown.message.orEmpty().contains("--kmi <KMI>"))

        for (release in listOf("", "6.6", "6.6.118-dirtywrap-test", "non-gki-6.6")) {
            val malformed = assertThrows(DirtyWrapArtifactException::class.java) {
                stager.stageIfNeeded(
                    workDir,
                    BackendKind.Cve2026_145930,
                    dirtyWrapBlob(release),
                )
            }
            val message = malformed.message.orEmpty()
            assertTrue(message.contains("malformed or non-GKI DirtyWrap release"))
            assertTrue(message.contains("python3 build.py kernel --kmi"))
        }

        for (blob in listOf<ByteArray?>(null, byteArrayOf(1, 2, 3))) {
            val unavailable = assertThrows(DirtyWrapArtifactException::class.java) {
                stager.stageIfNeeded(workDir, BackendKind.Cve2026_145930, blob)
            }
            assertTrue(unavailable.message.orEmpty().contains("unavailable or malformed"))
        }
        assertTrue(opened.isEmpty())
        assertOnlyFiles(workDir)
    }

    @Test
    fun `staging replaces a target symlink without touching the outside file`() = withWorkDir { root, workDir ->
        val outside = File(root, "outside.bin").apply { writeText("outside") }
        val target = File(workDir, helperName)
        try {
            Files.createSymbolicLink(target.toPath(), outside.toPath())
        } catch (_: Exception) {
            return@withWorkDir
        }
        stager(mapOf(helperAsset to helperBytes, moduleAsset to moduleBytes)).stage(workDir, defaultRelease)
        assertEquals("outside", outside.readText())
        assertFalse(Files.isSymbolicLink(target.toPath()))
        assertArrayEquals(helperBytes, target.readBytes())
        assertArrayEquals(moduleBytes, File(workDir, moduleName).readBytes())
    }

    private fun helperMaxBytes(): Long = 1024L * 1024L

    private class ZeroInputStream(private var remaining: Long) : InputStream() {
        override fun read(): Int = if (remaining-- > 0) 0 else -1

        override fun read(b: ByteArray, off: Int, len: Int): Int {
            if (remaining <= 0) return -1
            val count = minOf(len.toLong(), remaining).toInt()
            b.fill(0, off, off + count)
            remaining -= count
            return count
        }
    }

    private class FailingInputStream(
        private val prefix: ByteArray,
        private val error: IOException,
    ) : InputStream() {
        private var position = 0

        override fun read(): Int {
            if (position < prefix.size) return prefix[position++].toInt() and 0xff
            throw error
        }

        override fun read(b: ByteArray, off: Int, len: Int): Int {
            if (position >= prefix.size) throw error
            val count = minOf(len, prefix.size - position)
            System.arraycopy(prefix, position, b, off, count)
            position += count
            return count
        }
    }
}
