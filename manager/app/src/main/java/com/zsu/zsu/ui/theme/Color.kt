package com.zsu.zsu.ui.theme

import androidx.compose.ui.graphics.Color

// ZSU "Aurora" palette. The identifiers below are kept stable because screens
// and legacy components import them directly; the values drive the new look.
val PRIMARY = Color(0xFF0E7490)           // Deep polar cyan for light surfaces
val PRIMARY_LIGHT = Color(0xFF67E8F9)     // Luminous cyan for dark surfaces
val SECONDARY_LIGHT = Color(0xFFC4B5FD)   // Soft violet accent

val APP_DARK_BACKGROUND = Color(0xFF060A14)
val APP_DARK_SURFACE = Color(0xFF0C1324)
val APP_DARK_SURFACE_ELEVATED = Color(0xFF141D35)
val APP_DARK_OUTLINE = Color(0xFF2C3A58)
val APP_LIGHT_BACKGROUND = Color(0xFFF4F8FF)
val APP_LIGHT_SURFACE = Color(0xFFFFFFFF)
val APP_LIGHT_SURFACE_ELEVATED = Color(0xFFE7EEFA)

val PRIMARY_DARK = Color(0xFFA5F3FC)      // Pale cyan for dark tonal controls
val SECONDARY_DARK = Color(0xFFDDD6FE)    // Pale violet highlight

val AMOLED_BLACK = Color(0xFF000000)      // Pure black for AMOLED

// Kept for source compatibility with older screens; values follow the new brand.
val DARK_PURPLE = Color(0xFF312E81)
val DARK_GREY = Color(0xFF111A2E)         // Neutral cool slate

val GREEN = Color(0xFF34D399)             // Emerald
val RED = Color(0xFFFB7185)               // Rose
val YELLOW = Color(0xFFFBBF24)            // Amber
val ORANGE = Color(0xFFFB923C)            // Tangerine
