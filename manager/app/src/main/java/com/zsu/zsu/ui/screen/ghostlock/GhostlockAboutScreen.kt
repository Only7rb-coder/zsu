package com.zsu.zsu.ui.screen.ghostlock

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Code
import androidx.compose.material.icons.filled.Description
import androidx.compose.material.icons.filled.Extension
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Gavel
import androidx.compose.material.icons.filled.MenuBook
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.res.colorResource
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.zsu.zsu.BuildConfig
import com.zsu.zsu.R

@Composable
internal fun GhostlockAboutScreen(
    actions: com.zsu.zsu.ghostlock.ui.LSPrivilegeActions,
) {
    val uriHandler = LocalUriHandler.current
    GhostlockPage(
        title = stringResource(R.string.about),
        onBack = actions::onCloseAbout,
    ) { paddingValues ->
        LazyColumn(
            modifier = Modifier.fillMaxWidth(),
            contentPadding = PaddingValues(
                start = 16.dp,
                end = 16.dp,
                top = paddingValues.calculateTopPadding() + 8.dp,
                bottom = paddingValues.calculateBottomPadding() + 112.dp,
            ),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item(key = "hero") {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 8.dp, bottom = 12.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .size(96.dp)
                            .clip(CircleShape)
                            .background(
                                Brush.linearGradient(
                                    listOf(
                                        MaterialTheme.colorScheme.primary,
                                        MaterialTheme.colorScheme.tertiary,
                                    ),
                                ),
                            ),
                        contentAlignment = Alignment.Center,
                    ) {
                        Box(
                            modifier = Modifier
                                .size(82.dp)
                                .clip(CircleShape)
                                .background(colorResource(R.color.ic_launcher_background)),
                            contentAlignment = Alignment.Center,
                        ) {
                            Image(
                                painter = painterResource(R.mipmap.ic_launcher_foreground),
                                contentDescription = null,
                                modifier = Modifier.requiredSize(128.dp),
                            )
                        }
                    }
                    Text(
                        text = stringResource(R.string.app_name),
                        style = MaterialTheme.typography.displaySmall,
                        fontWeight = FontWeight.Black,
                    )
                    Text(
                        text = "v${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})",
                        style = MaterialTheme.typography.labelMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Text(
                        text = stringResource(R.string.ghostlock_about_tagline),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        textAlign = TextAlign.Center,
                    )
                }
            }
            item(key = "project-title") {
                GhostlockSectionLabel(
                    text = stringResource(R.string.about_project),
                    modifier = Modifier.padding(start = 4.dp, top = 4.dp),
                )
            }
            item(key = "zsu-source") {
                AboutLinkCard(
                    title = stringResource(R.string.ghostlock_zsu_source),
                    summary = "github.com/Only7rb-coder/zsu",
                    icon = Icons.Filled.Code,
                ) { uriHandler.openUri("https://github.com/Only7rb-coder/zsu") }
            }
            item(key = "source") {
                AboutLinkCard(
                    title = stringResource(R.string.about_source_code, "GitHub"),
                    summary = "github.com/LSPosed/LSPrivilege",
                    icon = Icons.Filled.Code,
                ) { uriHandler.openUri("https://github.com/LSPosed/LSPrivilege") }
            }
            item(key = "origins-title") {
                GhostlockSectionLabel(
                    text = stringResource(R.string.about_origins),
                    modifier = Modifier.padding(start = 4.dp, top = 4.dp),
                )
            }
            item(key = "cybermeowfia") {
                AboutLinkCard(
                    title = "CyberMeowfia",
                    summary = "github.com/NebuSec/CyberMeowfia",
                    icon = Icons.Filled.Extension,
                ) { uriHandler.openUri("https://github.com/NebuSec/CyberMeowfia") }
            }
            item(key = "ghostlock-oneplus") {
                AboutLinkCard(
                    title = "ghostlock-oneplus",
                    summary = "github.com/JoinChang/ghostlock-oneplus",
                    icon = Icons.Filled.Extension,
                ) { uriHandler.openUri("https://github.com/JoinChang/ghostlock-oneplus") }
            }
            item(key = "popsicle") {
                AboutLinkCard(
                    title = "CVE-2026-43499-popsicle",
                    summary = "github.com/x-spy/CVE-2026-43499-popsicle",
                    icon = Icons.Filled.Extension,
                ) { uriHandler.openUri("https://github.com/x-spy/CVE-2026-43499-popsicle") }
            }
            item(key = "licenses-title") {
                GhostlockSectionLabel(
                    text = stringResource(R.string.about_open_source),
                    modifier = Modifier.padding(start = 4.dp, top = 4.dp),
                )
            }
            item(key = "license") {
                AboutLinkCard(
                    title = "GNU General Public License v3.0",
                    summary = "github.com/LSPosed/LSPrivilege/LICENSE",
                    icon = Icons.Filled.Gavel,
                ) { uriHandler.openUri("https://github.com/LSPosed/LSPrivilege/blob/main/LICENSE") }
            }
            item(key = "kernelsu") {
                AboutLinkCard(
                    title = "KernelSU",
                    summary = "github.com/tiann/KernelSU",
                    icon = Icons.Filled.Favorite,
                ) { uriHandler.openUri("https://github.com/tiann/KernelSU") }
            }
            item(key = "miuix") {
                AboutLinkCard(
                    title = "miuix",
                    summary = "github.com/compose-miuix-ui/miuix",
                    icon = Icons.Filled.Favorite,
                ) { uriHandler.openUri("https://github.com/compose-miuix-ui/miuix") }
            }
            item(key = "shizuku") {
                AboutLinkCard(
                    title = "Shizuku",
                    summary = "github.com/RikkaApps/Shizuku",
                    icon = Icons.Filled.Favorite,
                ) { uriHandler.openUri("https://github.com/RikkaApps/Shizuku") }
            }
            item(key = "config") {
                AboutLinkCard(
                    title = "Typesafe Config",
                    summary = "github.com/lightbend/config",
                    icon = Icons.Filled.MenuBook,
                ) { uriHandler.openUri("https://github.com/lightbend/config") }
            }
            item(key = "compress") {
                AboutLinkCard(
                    title = "Apache Commons Compress",
                    summary = "commons.apache.org/proper/commons-compress",
                    icon = Icons.Filled.Description,
                ) { uriHandler.openUri("https://commons.apache.org/proper/commons-compress/") }
            }
            item(key = "copyright") {
                Text(
                    text = stringResource(R.string.opensource_info),
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    textAlign = TextAlign.Center,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}

@Composable
private fun AboutLinkCard(
    title: String,
    summary: String,
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    onClick: () -> Unit,
) {
    GhostlockCard(onClick = onClick) {
        GhostlockNavRow(
            title = title,
            summary = summary,
            icon = icon,
            onClick = onClick,
        )
    }
}
