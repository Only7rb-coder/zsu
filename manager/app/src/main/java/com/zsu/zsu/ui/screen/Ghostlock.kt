package com.zsu.zsu.ui.screen

import androidx.compose.runtime.Composable
import com.ramcosta.composedestinations.annotation.Destination
import com.ramcosta.composedestinations.annotation.RootGraph
import com.zsu.zsu.ui.screen.ghostlock.GhostlockRoute

@Destination<RootGraph>
@Composable
fun GhostlockScreen() {
    GhostlockRoute()
}
