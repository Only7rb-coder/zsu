package com.zsu.zsu.ghostlock.data

import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import com.zsu.zsu.ghostlock.data.profile.StrategyRequirement
import java.io.FileDescriptor

/**
 * Single owner of runtime environment probes. All probes run once at app
 * startup; matching reuses the cached result and the native exploit path never
 * probes the environment again.
 */
internal object EnvironmentProbe {
    /** TCP_ULP option number; optval is the NUL-terminated ULP name. */
    private const val TcpUlpOption = 31

    /* Os.setsockoptInt passes the int's 4-byte little-endian storage as
     * optval, so this value is exactly the bytes of "tls\0" (sizeof("tls")). */
    private const val TlsUlpValue = 0x00736c74

    /** Requirement bits satisfied by the host environment. */
    val satisfiedRequirements: ULong by lazy { probeAll() }

    /** Triggers the one-time probe during application startup. */
    fun warmUp(): ULong = satisfiedRequirements

    private fun probeAll(): ULong {
        var satisfied = 0uL
        if (probeKtls()) satisfied = satisfied or StrategyRequirement.KTLS_ENABLED.bit
        return satisfied
    }

    /**
     * kTLS probe: socket(AF_INET, SOCK_STREAM, 0) then
     * setsockopt(IPPROTO_TCP, TCP_ULP, "tls", sizeof("tls")). A fresh socket is
     * expected to fail with ENOTCONN when the ULP resolved, so ENOTCONN (or
     * success) means kTLS is enabled; ENOENT/ENOPROTOOPT mean it is not.
     */
    private fun probeKtls(): Boolean {
        var fd: FileDescriptor? = null
        return try {
            val socket = Os.socket(OsConstants.AF_INET, OsConstants.SOCK_STREAM, 0)
            fd = socket
            Os.setsockoptInt(socket, OsConstants.IPPROTO_TCP, TcpUlpOption, TlsUlpValue)
            true
        } catch (e: ErrnoException) {
            e.errno == OsConstants.ENOTCONN
        } catch (_: Throwable) {
            false
        } finally {
            fd?.let { runCatching { Os.close(it) } }
        }
    }
}
