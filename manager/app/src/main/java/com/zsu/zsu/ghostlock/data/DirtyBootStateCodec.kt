package com.zsu.zsu.ghostlock.data

import java.io.File

/**
 * Persists a dirty-exit marker tied to the current kernel `boot_id`
 * (`/proc/sys/kernel/random/boot_id`). Surviving app restarts prevents users
 * from retrying on a potentially corrupted kernel state, while a real reboot
 * produces a new `boot_id` and automatically clears the lock.
 */
data class DirtyBootRecord(
    val bootId: String,
    val strategyId: String,
    val reason: String,
    val recordedAt: Long,
)

object DirtyBootStateCodec {
    private const val BootIdPath = "/proc/sys/kernel/random/boot_id"

    fun readCurrentBootId(bootIdFile: File = File(BootIdPath)): String? = runCatching {
        bootIdFile.takeIf { it.isFile }?.readText()?.trim()?.takeIf { it.isNotEmpty() }
    }.getOrNull()

    fun encode(record: DirtyBootRecord): String {
        fun esc(text: String): String = text
            .replace("\\", "\\\\")
            .replace("\"", "\\\"")
            .replace("\n", " ")
            .replace("\r", " ")
        return buildString {
            append("{\n")
            append("  \"schema_version\": 1,\n")
            append("  \"boot_id\": \"").append(esc(record.bootId)).append("\",\n")
            append("  \"strategy_id\": \"").append(esc(record.strategyId)).append("\",\n")
            append("  \"reason\": \"").append(esc(record.reason)).append("\",\n")
            append("  \"recorded_at\": ").append(record.recordedAt).append('\n')
            append("}\n")
        }
    }

    fun decode(text: String): DirtyBootRecord? {
        val root = runCatching { HoconSupport.parseValue(text) }.getOrNull().asValueMap() ?: return null
        val bootId = (root["boot_id"] as? String)?.takeIf { it.isNotBlank() } ?: return null
        val strategyId = (root["strategy_id"] as? String).orEmpty()
        val reason = (root["reason"] as? String).orEmpty()
        val recordedAt = (root["recorded_at"] as? Number)?.toLong() ?: 0L
        return DirtyBootRecord(
            bootId = bootId,
            strategyId = strategyId,
            reason = reason,
            recordedAt = recordedAt,
        )
    }

    /**
     * Returns the active [DirtyBootRecord] only if its `bootId` matches
     * [currentBootId]. Returns null when there is no lock or after a reboot.
     */
    fun activeForBoot(text: String?, currentBootId: String?): DirtyBootRecord? {
        if (text.isNullOrBlank() || currentBootId.isNullOrBlank()) return null
        val record = decode(text) ?: return null
        return record.takeIf { it.bootId == currentBootId }
    }
}
