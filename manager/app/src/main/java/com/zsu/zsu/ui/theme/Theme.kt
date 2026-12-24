package com.zsu.zsu.ui.theme

import android.os.Build
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp

private val AppShapes = Shapes(
    extraSmall = RoundedCornerShape(6.dp),
    small = RoundedCornerShape(10.dp),
    medium = RoundedCornerShape(16.dp),
    large = RoundedCornerShape(24.dp),
    extraLarge = RoundedCornerShape(32.dp),
)

private val DarkColorScheme = darkColorScheme(
    primary = PRIMARY_LIGHT,
    onPrimary = Color(0xFF002A33),
    primaryContainer = Color(0xFF0A3A47),
    onPrimaryContainer = Color(0xFFC9F7FF),
    secondary = SECONDARY_LIGHT,
    onSecondary = Color(0xFF23185B),
    secondaryContainer = Color(0xFF302A63),
    onSecondaryContainer = Color(0xFFE9E3FF),
    tertiary = Color(0xFFFBBF24),
    onTertiary = Color(0xFF3B2600),
    tertiaryContainer = Color(0xFF543C0A),
    onTertiaryContainer = Color(0xFFFFE8B5),
    background = APP_DARK_BACKGROUND,
    onBackground = Color(0xFFE8EEFF),
    surface = APP_DARK_SURFACE,
    onSurface = Color(0xFFE8EEFF),
    surfaceVariant = APP_DARK_SURFACE_ELEVATED,
    onSurfaceVariant = Color(0xFFA9B7D6),
    surfaceContainerLowest = Color(0xFF04070F),
    surfaceContainerLow = Color(0xFF090F1E),
    surfaceContainer = APP_DARK_SURFACE,
    surfaceContainerHigh = APP_DARK_SURFACE_ELEVATED,
    surfaceContainerHighest = Color(0xFF1C2947),
    outline = APP_DARK_OUTLINE,
    outlineVariant = Color(0xFF1D2942),
    surfaceTint = PRIMARY_LIGHT,
    inverseSurface = Color(0xFFE8EEFF),
    inverseOnSurface = Color(0xFF111A2E),
    inversePrimary = PRIMARY,
    error = Color(0xFFFF8096),
    onError = Color(0xFF3F0010),
    errorContainer = Color(0xFF4C1422),
    onErrorContainer = Color(0xFFFFD9DF),
)

private val LightColorScheme = lightColorScheme(
    primary = PRIMARY,
    onPrimary = Color.White,
    primaryContainer = Color(0xFFC9F2FD),
    onPrimaryContainer = Color(0xFF003543),
    secondary = Color(0xFF5B4BC4),
    onSecondary = Color.White,
    secondaryContainer = Color(0xFFE7E1FF),
    onSecondaryContainer = Color(0xFF190B63),
    tertiary = Color(0xFFA65A00),
    onTertiary = Color.White,
    tertiaryContainer = Color(0xFFFFE2BE),
    onTertiaryContainer = Color(0xFF351E00),
    background = APP_LIGHT_BACKGROUND,
    onBackground = Color(0xFF0E172B),
    surface = APP_LIGHT_SURFACE,
    onSurface = Color(0xFF0E172B),
    surfaceVariant = APP_LIGHT_SURFACE_ELEVATED,
    onSurfaceVariant = Color(0xFF43516D),
    surfaceContainerLowest = Color.White,
    surfaceContainerLow = Color(0xFFF8FBFF),
    surfaceContainer = APP_LIGHT_SURFACE,
    surfaceContainerHigh = APP_LIGHT_SURFACE_ELEVATED,
    surfaceContainerHighest = Color(0xFFDCE5F5),
    outline = Color(0xFF7C8BA8),
    outlineVariant = Color(0xFFD3DCEB),
    surfaceTint = PRIMARY,
    inverseSurface = Color(0xFF152033),
    inverseOnSurface = Color(0xFFEDF2FF),
    inversePrimary = PRIMARY_LIGHT,
    error = Color(0xFFBA1A3C),
    onError = Color.White,
    errorContainer = Color(0xFFFFD9DF),
    onErrorContainer = Color(0xFF400012),
)

fun Color.blend(other: Color, ratio: Float): Color {
    val inverse = 1f - ratio
    return Color(
        red = red * inverse + other.red * ratio,
        green = green * inverse + other.green * ratio,
        blue = blue * inverse + other.blue * ratio,
        alpha = alpha,
    )
}

@Composable
fun KernelSUTheme(
    darkTheme: Boolean = isSystemInDarkTheme(),
    // Dynamic color is available on Android 12+
    dynamicColor: Boolean = false, // Keep the ZSU palette by default; callers may opt into wallpaper colors.
    amoledMode: Boolean = false,
    content: @Composable () -> Unit,
) {
    val colorScheme = when {
        amoledMode && darkTheme && dynamicColor && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S -> {
            val context = LocalContext.current
            val dynamicScheme = dynamicDarkColorScheme(context)
            dynamicScheme.copy(
                background = AMOLED_BLACK,
                surface = AMOLED_BLACK,
                surfaceVariant = dynamicScheme.surfaceVariant.blend(AMOLED_BLACK, 0.6f),
                surfaceContainer = dynamicScheme.surfaceContainer.blend(AMOLED_BLACK, 0.6f),
                surfaceContainerLow = dynamicScheme.surfaceContainerLow.blend(AMOLED_BLACK, 0.6f),
                surfaceContainerLowest = dynamicScheme.surfaceContainerLowest.blend(AMOLED_BLACK, 0.6f),
                surfaceContainerHigh = dynamicScheme.surfaceContainerHigh.blend(AMOLED_BLACK, 0.6f),
                surfaceContainerHighest = dynamicScheme.surfaceContainerHighest.blend(AMOLED_BLACK, 0.6f),
            )
        }
        dynamicColor && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S -> {
            val context = LocalContext.current
            if (darkTheme) dynamicDarkColorScheme(context) else dynamicLightColorScheme(context)
        }
        amoledMode && darkTheme -> {
            DarkColorScheme.copy(
                background = AMOLED_BLACK,
                surface = AMOLED_BLACK,
                surfaceVariant = DARK_GREY.blend(AMOLED_BLACK, 0.8f),
                surfaceContainer = DARK_GREY.blend(AMOLED_BLACK, 0.8f),
                surfaceContainerLow = DARK_GREY.blend(AMOLED_BLACK, 0.8f),
                surfaceContainerLowest = DARK_GREY.blend(AMOLED_BLACK, 0.8f),
                surfaceContainerHigh = DARK_GREY.blend(AMOLED_BLACK, 0.8f),
                surfaceContainerHighest = DARK_GREY.blend(AMOLED_BLACK, 0.8f),
            )
        }
        darkTheme -> DarkColorScheme
        else -> LightColorScheme
    }

    SystemBarStyle(
        darkMode = darkTheme,
    )

    MaterialTheme(
        colorScheme = colorScheme,
        typography = Typography,
        shapes = AppShapes,
        content = content,
    )
}

@Composable
private fun SystemBarStyle(
    darkMode: Boolean,
    statusBarScrim: Color = Color.Transparent,
    navigationBarScrim: Color = Color.Transparent,
) {
    val context = LocalContext.current
    val activity = context as ComponentActivity

    SideEffect {
        activity.enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.auto(
                statusBarScrim.toArgb(),
                statusBarScrim.toArgb(),
            ) { darkMode },
            navigationBarStyle = when {
                darkMode -> SystemBarStyle.dark(
                    navigationBarScrim.toArgb(),
                )

                else -> SystemBarStyle.light(
                    navigationBarScrim.toArgb(),
                    navigationBarScrim.toArgb(),
                )
            },
        )
    }
}
