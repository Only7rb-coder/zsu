package com.zsu.zsu.ui.component

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance

/**
 * Ambient ZSU "Aurora" backdrop. Screens opt in by using a transparent
 * Scaffold so the polar-cyan and violet glow stays visible behind content.
 */
@Composable
fun AuroraBackground(
    modifier: Modifier = Modifier,
    content: @Composable BoxScope.() -> Unit,
) {
    val scheme = MaterialTheme.colorScheme
    val dark = scheme.background.luminance() < 0.5f
    val primaryGlow = scheme.primary.copy(alpha = if (dark) 0.22f else 0.16f)
    val secondaryGlow = scheme.secondary.copy(alpha = if (dark) 0.17f else 0.11f)

    Box(
        modifier = modifier
            .fillMaxSize()
            .drawBehind {
                drawRect(
                    Brush.verticalGradient(
                        listOf(
                            scheme.background,
                            scheme.surfaceContainerLowest,
                            scheme.background,
                        ),
                    ),
                )
                val topRight = Offset(size.width * 0.92f, size.height * 0.02f)
                val topRightRadius = size.width * 0.92f
                drawCircle(
                    brush = Brush.radialGradient(
                        colors = listOf(primaryGlow, Color.Transparent),
                        center = topRight,
                        radius = topRightRadius,
                    ),
                    radius = topRightRadius,
                    center = topRight,
                )
                val midLeft = Offset(size.width * 0.02f, size.height * 0.32f)
                val midLeftRadius = size.width * 0.82f
                drawCircle(
                    brush = Brush.radialGradient(
                        colors = listOf(secondaryGlow, Color.Transparent),
                        center = midLeft,
                        radius = midLeftRadius,
                    ),
                    radius = midLeftRadius,
                    center = midLeft,
                )
            },
        content = content,
    )
}
