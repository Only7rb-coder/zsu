package com.zsu.zsu.ghostlock.data

import android.content.Context
import com.zsu.zsu.ghostlock.data.component.BackendKind
import com.zsu.zsu.ghostlock.data.profile.DeviceFacts
import com.zsu.zsu.ghostlock.data.profile.DirtyWrapModuleCatalog
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.nio.file.attribute.PosixFilePermissions

class DirtyWrapArtifactException(message: String) : IOException(message)

/**
 * Stages the source-built DirtyWrap helper and kernel module from APK assets
 * into the native workDir (LSPRIVILEGE_HOME). Non-DirtyWrap backends do no I/O.
 */
class DirtyWrapArtifactStager(
    private val openAsset: (String) -> InputStream?,
) {
    constructor(context: Context) : this({ path ->
        try {
            context.assets.open(path)
        } catch (_: IOException) {
            null
        }
    })

    /**
     * Stages artifacts when [backendKind] is DirtyWrap; returns false without
     * touching the filesystem for every other backend.
     */
    fun stageIfNeeded(
        workDir: File,
        backendKind: BackendKind,
        profileBlob: ByteArray?,
    ): Boolean {
        if (backendKind != BackendKind.Cve2026_145930) return false
        val document = profileBlob?.let(NativeProfileDocument::fromBinary)
            ?: throw DirtyWrapArtifactException(
                "DirtyWrap profile is unavailable or malformed; " +
                    "build with `$ModuleBuildHint` and rebuild with `$ApkBuildHint`",
            )
        stage(workDir, document.release)
        return true
    }

    /** Decodes the supplied PRIV1 document to detect the DirtyWrap backend. */
    fun stageIfNeeded(workDir: File, profileBlob: ByteArray): Boolean {
        val document = NativeProfileDocument.fromBinary(profileBlob) ?: return false
        val backendKind = BackendKind.fromWire(document.backendKind.toInt()) ?: return false
        return stageIfNeeded(workDir, backendKind, profileBlob)
    }

    fun stage(workDir: File, release: String) {
        val kmi = DeviceFacts(release).kmi
            ?: throw DirtyWrapArtifactException(
                "malformed or non-GKI DirtyWrap release '$release'; " +
                    "expected a standard uname release with major.minor and -androidN-; " +
                    "build with `$ModuleBuildHint` and rebuild with `$ApkBuildHint`",
            )
        val moduleFileName = DirtyWrapModuleCatalog.filenameFor(kmi)
            ?: throw DirtyWrapArtifactException(
                "unsupported DirtyWrap KMI '$kmi' for release '$release'; " +
                    "supported KMIs ${DirtyWrapModuleCatalog.kmis.joinToString()}; " +
                    "modules are dirtywrap-<kmi>.ko; " +
                    "build with `$ModuleBuildHint` and rebuild with `$ApkBuildHint`",
            )
        val moduleBuildHint = moduleBuildHintFor(kmi)
        requireWorkDir(workDir)
        val helperAssetPath = "$AssetDirectory/$HelperAssetName"
        val moduleAssetPath = "$AssetDirectory/$moduleFileName"
        val helperInput = openRequiredAsset(helperAssetPath, HelperAssetName, HelperBuildHint)
        val moduleInput = try {
            openRequiredAsset(moduleAssetPath, moduleFileName, moduleBuildHint)
        } catch (error: Exception) {
            runCatching { helperInput.close() }
            throw error
        }
        try {
            helperInput.use { source ->
                stageAsset(
                    workDir, source, helperAssetPath, HelperAssetName,
                    HelperMaxBytes, HelperBuildHint,
                )
            }
            moduleInput.use { source ->
                stageAsset(
                    workDir, source, moduleAssetPath, moduleFileName,
                    ModuleMaxBytes, moduleBuildHint,
                )
            }
        } catch (error: Throwable) {
            runCatching { moduleInput.close() }
            throw error
        }
    }

    private fun requireWorkDir(workDir: File) {
        val path = workDir.toPath()
        if (Files.isSymbolicLink(path)) {
            throw DirtyWrapArtifactException(
                "refusing DirtyWrap workDir symbolic link ${workDir.absolutePath}",
            )
        }
        if (!workDir.isDirectory && !workDir.mkdirs() && !workDir.isDirectory) {
            throw DirtyWrapArtifactException(
                "cannot create DirtyWrap workDir ${workDir.absolutePath}",
            )
        }
        if (Files.isSymbolicLink(path)) {
            throw DirtyWrapArtifactException(
                "refusing DirtyWrap workDir symbolic link ${workDir.absolutePath}",
            )
        }
    }

    private fun openRequiredAsset(
        assetPath: String,
        targetName: String,
        buildHint: String,
    ): InputStream = openAsset(assetPath) ?: throw DirtyWrapArtifactException(
        "missing DirtyWrap asset '$assetPath' for $targetName; " +
            "build source artifacts with `$buildHint` and rebuild the APK with `$ApkBuildHint`",
    )

    private fun stageAsset(
        workDir: File,
        source: InputStream,
        assetPath: String,
        targetName: String,
        maxBytes: Long,
        buildHint: String,
    ) {
        val target = File(workDir, targetName)
        ensureInsideWorkDir(workDir, target)
        var temp: File? = null
        try {
            val tempFile = createOwnerOnlyTempFile(workDir, targetName)
            temp = tempFile
            var copied = 0L
            FileOutputStream(tempFile).use { out ->
                val buffer = ByteArray(CopyBufferBytes)
                while (true) {
                    val read = source.read(buffer)
                    if (read < 0) break
                    if (read == 0) continue
                    copied += read.toLong()
                    if (copied > maxBytes) {
                        throw DirtyWrapArtifactException(
                            "DirtyWrap asset $assetPath exceeds $maxBytes bytes; " +
                                "build with `$buildHint` and rebuild with `$ApkBuildHint`",
                        )
                    }
                    out.write(buffer, 0, read)
                }
                if (copied <= 0L) {
                    throw DirtyWrapArtifactException(
                        "DirtyWrap asset $assetPath is empty; " +
                            "build with `$buildHint` and rebuild with `$ApkBuildHint`",
                    )
                }
                out.flush()
                out.fd.sync()
            }
            if (tempFile.length() != copied) {
                throw DirtyWrapArtifactException(
                    "DirtyWrap staging size mismatch for $assetPath",
                )
            }
            moveAtomically(tempFile, target)
            temp = null
            if (target.length() != copied) {
                throw DirtyWrapArtifactException(
                    "DirtyWrap staged size mismatch for $targetName",
                )
            }
        } finally {
            temp?.let { runCatching { it.delete() } }
        }
    }

    private fun ensureInsideWorkDir(workDir: File, target: File) {
        val dir = workDir.toPath().toAbsolutePath().normalize()
        val file = target.toPath().toAbsolutePath().normalize()
        if (file.parent != dir || target.name.isEmpty()) {
            throw DirtyWrapArtifactException(
                "refusing to stage outside DirtyWrap workDir: ${target.path}",
            )
        }
    }

    private fun createOwnerOnlyTempFile(workDir: File, targetName: String): File {
        val dir = workDir.toPath()
        val prefix = ".$targetName-"
        val posix = dir.fileSystem.supportedFileAttributeViews().contains("posix")
        val temp = if (posix) {
            Files.createTempFile(
                dir,
                prefix,
                TempSuffix,
                PosixFilePermissions.asFileAttribute(OwnerOnlyPermissions),
            ).toFile()
        } else {
            Files.createTempFile(dir, prefix, TempSuffix).toFile()
        }
        try {
            ensureOwnerOnly(temp)
        } catch (error: Throwable) {
            runCatching { temp.delete() }
            throw error
        }
        return temp
    }

    private fun ensureOwnerOnly(file: File) {
        val path = file.toPath()
        if (path.fileSystem.supportedFileAttributeViews().contains("posix")) {
            Files.setPosixFilePermissions(path, OwnerOnlyPermissions)
            return
        }
        file.setReadable(false, false)
        file.setWritable(false, false)
        file.setExecutable(false, false)
        file.setReadable(true, true)
        file.setWritable(true, true)
    }

    private fun moveAtomically(source: File, target: File) {
        val src = source.toPath()
        val dst = target.toPath()
        try {
            Files.move(
                src,
                dst,
                StandardCopyOption.ATOMIC_MOVE,
                StandardCopyOption.REPLACE_EXISTING,
            )
        } catch (_: AtomicMoveNotSupportedException) {
            Files.move(src, dst, StandardCopyOption.REPLACE_EXISTING)
        } catch (_: UnsupportedOperationException) {
            Files.move(src, dst, StandardCopyOption.REPLACE_EXISTING)
        }
    }

    private companion object {
        const val AssetDirectory = "dirtywrap"
        const val HelperAssetName = "dirtywrap-crash-dump-helper"
        const val HelperMaxBytes = 1024L * 1024L
        const val ModuleMaxBytes = 64L * 1024L * 1024L
        const val CopyBufferBytes = 64 * 1024
        const val TempSuffix = ".tmp"
        const val HelperBuildHint = "python3 build.py userspace"
        const val ModuleBuildHintPrefix = "python3 build.py kernel --kmi"
        const val ModuleBuildHint = "$ModuleBuildHintPrefix <KMI>"
        const val ApkBuildHint = "python3 build.py apk"
        val OwnerOnlyPermissions = PosixFilePermissions.fromString("rw-------")

        fun moduleBuildHintFor(kmi: String): String = "$ModuleBuildHintPrefix $kmi"
    }
}
