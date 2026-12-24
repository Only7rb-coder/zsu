package com.zsu.zsu.ghostlock.data.profile

/** Parsed `major.minor[.patch]` kernel version tuple for range matching. */
data class KernelVersion(
    val major: Int,
    val minor: Int,
    val patch: Int = 0,
) : Comparable<KernelVersion> {
    override fun compareTo(other: KernelVersion): Int =
        compareValuesBy(this, other, KernelVersion::major, KernelVersion::minor, KernelVersion::patch)

    override fun toString(): String = "$major.$minor.$patch"

    companion object {
        private val PrefixRegex = Regex("""^(\d+)\.(\d+)(?:\.(\d+))?""")

        fun parse(text: String?): KernelVersion? {
            if (text.isNullOrBlank()) return null
            val m = PrefixRegex.find(text.trim()) ?: return null
            val major = m.groupValues[1].toIntOrNull() ?: return null
            val minor = m.groupValues[2].toIntOrNull() ?: return null
            val patch = m.groupValues[3].takeIf { it.isNotEmpty() }?.toIntOrNull() ?: 0
            return KernelVersion(major, minor, patch)
        }
    }
}

/**
 * Unprivileged device facts gathered on the Android frontend for matching
 * exact and generic exploit strategies. Pure data so matching is fully
 * testable on the JVM.
 */
data class DeviceFacts(
    val unameRelease: String,
    val sdkInt: Int = 0,
    val securityPatch: String = "",
    val brand: String = "",
    val socName: String = "",
    /** Requirement bits satisfied by the one-time startup environment probe. */
    val satisfiedRequirements: ULong = 0uL,
) {
    val kernelVersion: KernelVersion? = KernelVersion.parse(unameRelease)

    /**
     * Extracts Android GKI KMI token such as `android15-6.6` from standard
     * releases like `6.6.118-android15-8-g...`, or null for non-GKI strings.
     */
    val kmi: String? = run {
        val ver = kernelVersion ?: return@run null
        val androidGen = AndroidGenRegex.find(unameRelease)?.groupValues?.getOrNull(1) ?: return@run null
        "android$androidGen-${ver.major}.${ver.minor}"
    }

    companion object {
        private val AndroidGenRegex = Regex("""-android(\d+)-""")
    }
}
