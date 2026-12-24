package com.zsu.zsu.ghostlock.data.component

/**
 * App-side component identifiers mirroring the native dispatch catalogue
 * (`route/component_catalog.hpp`). Unknown ids are rejected at decode time,
 * while known-but-unavailable ids decode and are gated before execution.
 */

/** Frontend component ids; wire values match native `kFrontend*`. */
enum class FrontendKind(val wire: Int, val token: String) {
    RootChild(1, "root_child"),
    UmhForward(2, "umh_forward"),
    ;

    companion object {
        fun fromToken(token: String?): FrontendKind? = entries.firstOrNull { it.token == token }

        fun fromWire(wire: Int): FrontendKind? = entries.firstOrNull { it.wire == wire }
    }
}

/** Backend (vulnerability primitive) ids; wire values match native `kBackend*`. */
enum class BackendKind(val wire: Int, val token: String) {
    Cve2026_43499(1, "cve_2026_43499"),
    Cve2026_64560(2, "cve_2026_64560"),
    Cve2026_145930(3, "cve_2026_145930"),
    ;

    companion object {
        fun fromToken(token: String?): BackendKind? = entries.firstOrNull { it.token == token }

        fun fromWire(wire: Int): BackendKind? = entries.firstOrNull { it.wire == wire }
    }
}

/** Availability is owned here for the App, mirroring the native catalog. */
object ComponentAvailability {
    fun frontendAvailable(kind: FrontendKind): Boolean =
        kind == FrontendKind.RootChild || kind == FrontendKind.UmhForward

    fun backendAvailable(kind: BackendKind): Boolean =
        kind == BackendKind.Cve2026_43499 || kind == BackendKind.Cve2026_145930
}
