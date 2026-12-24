package com.zsu.zsu.ghostlock.shizuku

import org.junit.Assert.assertEquals
import org.junit.Test
import com.zsu.zsu.ghostlock.data.DirtyWrapArtifactException
import java.io.IOException

class LSPrivilegeUserServiceExitContractTest {
    @Test
    fun `artifact staging failures exit clean skip while other errors stay 1`() {
        assertEquals(6, LSPrivilegeUserService.CleanSkipExitCode)
        assertEquals(
            6,
            LSPrivilegeUserService.failureExitCode(
                DirtyWrapArtifactException("missing DirtyWrap asset"),
            ),
        )
        assertEquals(1, LSPrivilegeUserService.failureExitCode(IOException("other error")))
        assertEquals(
            1,
            LSPrivilegeUserService.failureExitCode(IllegalStateException("other error")),
        )
    }
}
