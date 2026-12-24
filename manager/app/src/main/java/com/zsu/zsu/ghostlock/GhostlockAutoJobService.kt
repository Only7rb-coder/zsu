package com.zsu.zsu.ghostlock

import android.app.job.JobParameters
import android.app.job.JobService
import android.os.Build
import android.util.Log
import com.zsu.zsu.ghostlock.data.AndroidLSPrivilegeRepository
import com.zsu.zsu.ghostlock.domain.model.CpuPair
import com.zsu.zsu.ghostlock.domain.model.ShizukuStatus
import com.zsu.zsu.ghostlock.domain.model.SupportState
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch

/** Runs one post-boot GhostLock attempt without keeping a background service alive. */
class GhostlockAutoJobService : JobService() {
    private val jobScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private var activeRun: kotlinx.coroutines.Job? = null

    private sealed interface AutoOutcome {
        data object Skipped : AutoOutcome
        data object Succeeded : AutoOutcome
        data class Failed(val exitCode: Int) : AutoOutcome
    }

    override fun onStartJob(params: JobParameters): Boolean {
        if (!GhostlockAutoMode.isEnabled(this)) return false
        val supportedAbi = Build.SUPPORTED_ABIS.any { it == "arm64-v8a" }
        if (!supportedAbi) return false
        if (activeRun?.isActive == true) return false
        if (!GhostlockAutoMode.claimAttempt(this)) return false
        activeRun = jobScope.launch {
            val repository = AndroidLSPrivilegeRepository(applicationContext)
            val outcome = try {
                runAutoAttempt(repository)
            } catch (error: Throwable) {
                Log.e("ZSU-GhostLock", "auto GhostLock attempt failed", error)
                AutoOutcome.Failed(-1)
            } finally {
                runCatching { repository.close() }
            }
            when (outcome) {
                AutoOutcome.Skipped -> GhostlockAutoMode.clearAttempt(applicationContext)
                AutoOutcome.Succeeded -> GhostlockAutoMode.clearAttempt(applicationContext)
                is AutoOutcome.Failed -> {
                    GhostlockAutoMode.clearAttempt(applicationContext)
                    /* A completed native failure is not retryable: the route
                     * may have partially changed kernel state. Require the
                     * user to inspect the log and explicitly re-arm Auto mode. */
                    GhostlockAutoMode.disableAfterFailure(applicationContext)
                }
            }
            activeRun = null
            jobFinished(params, false)
        }
        return true
    }

    private suspend fun runAutoAttempt(repository: AndroidLSPrivilegeRepository): AutoOutcome {
        val snapshot = repository.snapshot()
        val hasRunnableQueue = snapshot.probeQueue.any { it.runnable }
        if (snapshot.supportState == SupportState.DIRTY_REBOOT_REQUIRED) return AutoOutcome.Skipped
        if (!snapshot.kernelSupported && !hasRunnableQueue) return AutoOutcome.Skipped
        val pair = snapshot.cpuPairs.getOrNull(snapshot.selectedCpuPair) ?: CpuPair(0, 1)
        val config = repository.profileController().load(snapshot.kernelRelease, pair)
        if (!config.hasProfile && !hasRunnableQueue) {
            /* No profile for this kernel: nothing ran, so the attempt is
             * simply consumed without disabling Auto mode. */
            return AutoOutcome.Skipped
        }
        val useShizuku = snapshot.shizukuEnabled
        if (useShizuku && snapshot.shizukuStatus != ShizukuStatus.READY) {
            /* Shizuku is not ready in this boot; leave Auto mode armed. */
            return AutoOutcome.Skipped
        }
        val code = if (useShizuku) {
            repository.runExploitWithShizuku(pair) { line ->
                Log.d("ZSU-GhostLock", line)
            }
        } else {
            repository.runExploit(pair) { line ->
                Log.d("ZSU-GhostLock", line)
            }
        }
        return if (code == 0) AutoOutcome.Succeeded else AutoOutcome.Failed(code)
    }

    override fun onStopJob(params: JobParameters): Boolean {
        activeRun?.cancel()
        activeRun = null
        return true
    }

    override fun onDestroy() {
        jobScope.cancel()
        super.onDestroy()
    }
}
