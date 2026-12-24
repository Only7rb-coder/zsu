package com.zsu.zsu.ghostlock.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test
import com.zsu.zsu.ghostlock.data.component.BackendKind

class DirtyBootStateCodecTest {
    @Test
    fun `dirty record stays active for same boot_id and clears after reboot`() {
        val encoded = DirtyBootStateCodec.encode(
            DirtyBootRecord(
                bootId = "boot-uuid-1111",
                strategyId = "generic-example",
                reason = "exit code 2",
                recordedAt = 123456L,
            ),
        )

        val sameBoot = DirtyBootStateCodec.activeForBoot(encoded, "boot-uuid-1111")
        assertNotNull(sameBoot)
        assertEquals("generic-example", sameBoot!!.strategyId)
        assertEquals("exit code 2", sameBoot.reason)

        val afterReboot = DirtyBootStateCodec.activeForBoot(encoded, "boot-uuid-2222")
        assertNull(afterReboot)
    }

    @Test
    fun `RunStateCodec recovers stuck step using backend declared in state file`() {
        val state = RunStateCodec.encode(
            steps = linkedMapOf(
                "probe" to RunStateCodec.Completed,
                "exploit" to RunStateCodec.InProgress,
                "handoff" to RunStateCodec.NotStarted,
            ),
            updatedAt = 999L,
            backend = BackendKind.Cve2026_64560.token,
            strategyId = "generic-64560",
        )
        assertEquals("exploit", RunStateCodec.parseStuckStep(state))
    }
}
