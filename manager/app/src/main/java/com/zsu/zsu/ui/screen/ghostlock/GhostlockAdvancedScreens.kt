package com.zsu.zsu.ui.screen.ghostlock

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.expandVertically
import androidx.compose.animation.shrinkVertically
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.ChevronRight
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Description
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Download
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.FileOpen
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.Link
import androidx.compose.material.icons.filled.Save
import androidx.compose.material.icons.filled.Security
import androidx.compose.material.icons.filled.Share
import androidx.compose.material.icons.filled.Tune
import androidx.compose.material.icons.filled.UploadFile
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.zsu.zsu.BuildConfig
import com.zsu.zsu.R
import com.zsu.zsu.ghostlock.domain.model.FieldValue
import com.zsu.zsu.ghostlock.domain.model.ProfileFieldNode
import com.zsu.zsu.ghostlock.domain.model.UserProfileFile
import com.zsu.zsu.ghostlock.ui.LSPrivilegeActions
import com.zsu.zsu.ghostlock.ui.LSPrivilegeUiState
import com.zsu.zsu.ghostlock.ui.fieldLabel
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private const val ProfileDocsBase = "https://github.com/LSPosed/LSPrivilege/blob/main/docs/kernel_profiles/"

private fun profileDocsUrl(): String =
    ProfileDocsBase + if (Locale.getDefault().language == "zh") {
        "PROFILE_SCHEMA_ZH.md"
    } else {
        "PROFILE_SCHEMA.md"
    }

internal val OverrideHighlight = Color(0xFFF5A623)
internal val FieldErrorHighlight = Color(0xFFE53935)

internal fun isFieldInputInvalid(text: String): Boolean = text.trim().toLongOrNull() == null

private fun releaseSummary(releases: List<String>): String {
    if (releases.isEmpty()) return ""
    val head = releases.take(3).joinToString(", ")
    return if (releases.size > 3) "$head +${releases.size - 3}" else head
}

private fun formatFileSize(bytes: Long): String = when {
    bytes >= 1024 * 1024 -> String.format(Locale.US, "%.1f MB", bytes / (1024.0 * 1024.0))
    bytes >= 1024 -> String.format(Locale.US, "%.1f KB", bytes / 1024.0)
    else -> "$bytes B"
}

private fun formatProfileTime(millis: Long): String =
    SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.getDefault()).format(Date(millis))

@Composable
private fun GhostlockAdvancedLazy(
    paddingValues: PaddingValues,
    content: androidx.compose.foundation.lazy.LazyListScope.() -> Unit,
) {
    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(
            start = 16.dp,
            end = 16.dp,
            top = paddingValues.calculateTopPadding() + 8.dp,
            bottom = paddingValues.calculateBottomPadding() + 112.dp,
        ),
        verticalArrangement = Arrangement.spacedBy(12.dp),
        content = content,
    )
}

@Composable
internal fun GhostlockAdvancedScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    GhostlockPage(
        title = stringResource(R.string.advanced_settings),
        onBack = actions::onCloseAdvanced,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "forceAttack") {
                GhostlockCard {
                    GhostlockSwitchRow(
                        title = stringResource(R.string.force_attack_test_label),
                        summary = stringResource(R.string.force_attack_test_summary),
                        checked = state.forceAttackTestEnabled,
                        onCheckedChange = actions::onForceAttackTestChanged,
                    )
                }
            }
            item(key = "override") {
                GhostlockCard(onClick = actions::onOpenParameters) {
                    GhostlockNavRow(
                        title = stringResource(R.string.parameters),
                        summary = stringResource(R.string.parameters_summary),
                        icon = Icons.Filled.Tune,
                        onClick = actions::onOpenParameters,
                    )
                }
            }
            item(key = "export") {
                GhostlockCard {
                    GhostlockSwitchRow(
                        title = stringResource(R.string.debug_export_log),
                        summary = stringResource(R.string.debug_export_log_summary),
                        checked = state.debugExportEnabled,
                        onCheckedChange = actions::onDebugExportChanged,
                    )
                    AnimatedVisibility(
                        visible = state.debugExportEnabled,
                        enter = expandVertically(),
                        exit = shrinkVertically(),
                    ) {
                        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                            HorizontalDivider(
                                color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f),
                            )
                            GhostlockNavRow(
                                title = stringResource(R.string.debug_export_location),
                                summary = state.debugExportLocation,
                                icon = Icons.Filled.Folder,
                                onClick = actions::onDebugExportLocationPick,
                            )
                            GhostlockSwitchRow(
                                title = stringResource(R.string.debug_kernel_log),
                                summary = stringResource(R.string.debug_kernel_log_summary),
                                checked = state.debugKernelLogEnabled,
                                onCheckedChange = actions::onDebugKernelLogChanged,
                            )
                        }
                    }
                    if (!BuildConfig.DEBUG) {
                        Text(
                            text = stringResource(R.string.debug_build_hint),
                            modifier = Modifier.padding(top = 4.dp),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }
            item(key = "about") {
                GhostlockCard(onClick = actions::onShowAbout) {
                    GhostlockNavRow(
                        title = stringResource(R.string.about),
                        summary = stringResource(R.string.about_summary),
                        icon = Icons.Filled.Info,
                        onClick = actions::onShowAbout,
                    )
                }
            }
        }
    }
}

@Composable
internal fun GhostlockParametersScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    val uriHandler = LocalUriHandler.current
    GhostlockPage(
        title = stringResource(R.string.parameters),
        onBack = actions::onCloseParameters,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "loaded") {
                val loadedText = if (!state.executionHasProfile) {
                    stringResource(R.string.profile_not_loaded)
                } else {
                    state.activeUserProfile?.let { profile ->
                        stringResource(R.string.loaded_user_profile, profile)
                    } ?: stringResource(
                        R.string.builtin_profile_label,
                        state.activeBuiltinProfile ?: stringResource(R.string.load_builtin_auto),
                    )
                }
                GhostlockBanner(
                    title = stringResource(R.string.ghostlock_active_profile),
                    text = loadedText,
                )
            }
            item(key = "load") {
                GhostlockCard(onClick = actions::onOpenLoadConfig) {
                    GhostlockNavRow(
                        title = stringResource(R.string.load_config_title),
                        summary = stringResource(R.string.load_config_summary),
                        icon = Icons.Filled.FileOpen,
                        onClick = actions::onOpenLoadConfig,
                    )
                }
            }
            if (state.executionHasProfile) {
                item(key = "override") {
                    GhostlockCard(onClick = actions::onOpenProfileOverrides) {
                        GhostlockNavRow(
                            title = stringResource(R.string.edit_loaded_profile),
                            summary = stringResource(R.string.override_summary),
                            icon = Icons.Filled.Edit,
                            onClick = actions::onOpenProfileOverrides,
                        )
                    }
                }
            }
            item(key = "docs") {
                GhostlockCard(onClick = { uriHandler.openUri(profileDocsUrl()) }) {
                    GhostlockNavRow(
                        title = stringResource(R.string.profile_docs),
                        summary = stringResource(R.string.profile_docs_summary),
                        icon = Icons.Filled.Description,
                        onClick = { uriHandler.openUri(profileDocsUrl()) },
                    )
                }
            }
            if (state.executionHasProfile) {
                item(key = "actions") {
                    Button(
                        onClick = actions::onExportProfile,
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(52.dp),
                        shape = RoundedCornerShape(16.dp),
                    ) {
                        Icon(Icons.Filled.Share, contentDescription = null, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(8.dp))
                        Text(
                            stringResource(R.string.override_export),
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            }
        }
    }
}

@Composable
internal fun GhostlockLoadConfigScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    GhostlockPage(
        title = stringResource(R.string.load_config_title),
        onBack = actions::onCloseLoadConfig,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "import-conf") {
                GhostlockCard(onClick = actions::onImportOffsetsHocon) {
                    GhostlockNavRow(
                        title = stringResource(R.string.action_import_offsets_conf),
                        icon = Icons.Filled.UploadFile,
                        onClick = actions::onImportOffsetsHocon,
                    )
                }
            }
            item(key = "import-json") {
                GhostlockCard(onClick = actions::onImportOffsetsJson) {
                    GhostlockNavRow(
                        title = stringResource(R.string.action_import_offsets_json),
                        icon = Icons.Filled.UploadFile,
                        onClick = actions::onImportOffsetsJson,
                    )
                }
            }
            item(key = "parse-ota") {
                GhostlockCard(onClick = actions::onParseOta) {
                    GhostlockNavRow(
                        title = stringResource(R.string.action_parse_ota),
                        icon = Icons.Filled.Link,
                        onClick = actions::onParseOta,
                    )
                }
            }
            item(key = "parse-image") {
                GhostlockCard(onClick = actions::onParseImage) {
                    GhostlockNavRow(
                        title = stringResource(R.string.action_parse),
                        icon = Icons.Filled.Download,
                        onClick = actions::onParseImage,
                    )
                }
            }
            item(key = "user-title") {
                GhostlockSectionLabel(
                    text = stringResource(R.string.user_profiles_title),
                    modifier = Modifier.padding(top = 6.dp, start = 4.dp),
                )
            }
            item(key = "builtin") {
                GhostlockCard(onClick = actions::onOpenBuiltinProfiles) {
                    val badge = if (state.executionHasProfile && state.activeUserProfile == null) {
                        stringResource(R.string.user_profile_loaded_badge)
                    } else {
                        null
                    }
                    GhostlockNavRow(
                        title = stringResource(R.string.load_builtin_profile),
                        summary = stringResource(R.string.load_builtin_summary),
                        icon = Icons.Filled.Security,
                        badge = badge,
                        onClick = actions::onOpenBuiltinProfiles,
                    )
                }
            }
            if (state.userProfiles.isEmpty()) {
                item(key = "user-empty") {
                    GhostlockBanner(text = stringResource(R.string.user_profiles_empty))
                }
            }
            items(state.userProfiles, key = { it.name }) { profile ->
                UserProfileCard(
                    profile = profile,
                    loaded = state.executionHasProfile && profile.name == state.activeUserProfile,
                    onClick = { actions.onOpenUserProfileDetail(profile.name) },
                )
            }
        }
    }
}

@Composable
private fun UserProfileCard(
    profile: UserProfileFile,
    loaded: Boolean,
    onClick: () -> Unit,
) {
    val status = if (profile.parseError) {
        stringResource(R.string.user_profile_parse_error)
    } else {
        releaseSummary(profile.releases)
    }
    val metadata = stringResource(
        R.string.user_profile_meta,
        formatFileSize(profile.sizeBytes),
        formatProfileTime(profile.importedAt),
    )
    GhostlockCard(onClick = onClick) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .then(
                        Modifier.padding(0.dp),
                    ),
                contentAlignment = Alignment.Center,
            ) {
                Surface(
                    shape = RoundedCornerShape(12.dp),
                    color = MaterialTheme.colorScheme.secondary.copy(alpha = 0.15f),
                ) {
                    Icon(
                        imageVector = Icons.Filled.Description,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.secondary,
                        modifier = Modifier.padding(8.dp).size(20.dp),
                    )
                }
            }
            Spacer(Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = profile.name,
                    style = MaterialTheme.typography.titleSmall,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                )
                Text(
                    text = status,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Text(
                    text = metadata,
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            Column(horizontalAlignment = Alignment.End) {
                Text(
                    text = "v${profile.version}",
                    style = MaterialTheme.typography.labelMedium,
                    fontWeight = FontWeight.Bold,
                    color = if (profile.version == 1) FieldErrorHighlight
                    else MaterialTheme.colorScheme.onSurfaceVariant,
                )
                if (loaded) {
                    Icon(
                        imageVector = Icons.Filled.CheckCircle,
                        contentDescription = stringResource(R.string.user_profile_loaded_badge),
                        tint = OverrideHighlight,
                        modifier = Modifier.padding(top = 4.dp).size(18.dp),
                    )
                }
            }
        }
    }
}

@Composable
internal fun GhostlockUserProfileDetailScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    val name = state.userProfileDetail ?: return
    val profile = state.userProfiles.firstOrNull { it.name == name }
    val loaded = state.executionHasProfile && name == state.activeUserProfile
    GhostlockPage(
        title = stringResource(R.string.user_profile_detail),
        onBack = actions::onCloseUserProfileDetail,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "info") {
                val details = if (profile == null) "" else buildList {
                    add(
                        if (profile.parseError) stringResource(R.string.user_profile_parse_error)
                        else releaseSummary(profile.releases),
                    )
                    add(
                        stringResource(
                            R.string.user_profile_meta,
                            formatFileSize(profile.sizeBytes),
                            formatProfileTime(profile.importedAt),
                        ),
                    )
                    add(stringResource(R.string.user_profile_version, profile.version))
                    if (loaded) add(stringResource(R.string.user_profile_loaded_badge))
                }.joinToString("\n")
                GhostlockBanner(
                    title = profile?.name ?: name,
                    text = details,
                    warning = profile?.parseError == true,
                )
            }
            if (profile != null) {
                item(key = "load") {
                    Button(
                        onClick = {
                            if (loaded) actions.onUnloadUserProfile()
                            else actions.onLoadUserProfile(profile.name)
                        },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(52.dp),
                        shape = RoundedCornerShape(16.dp),
                        colors = if (loaded) {
                            ButtonDefaults.buttonColors(
                                containerColor = MaterialTheme.colorScheme.secondaryContainer,
                                contentColor = MaterialTheme.colorScheme.onSecondaryContainer,
                            )
                        } else {
                            ButtonDefaults.buttonColors()
                        },
                    ) {
                        Icon(
                            imageVector = if (loaded) Icons.Filled.Close else Icons.Filled.CheckCircle,
                            contentDescription = null,
                            modifier = Modifier.size(18.dp),
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            stringResource(
                                if (loaded) R.string.user_profile_unload
                                else R.string.user_profile_load,
                            ),
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
                if (profile.version == 1) {
                    item(key = "legacy-notice") {
                        GhostlockBanner(text = stringResource(R.string.user_profile_legacy_notice))
                    }
                    item(key = "convert") {
                        GhostlockActionCard(
                            title = stringResource(R.string.user_profile_convert),
                            icon = Icons.Filled.UploadFile,
                            onClick = { actions.onConvertUserProfile(profile.name) },
                        )
                    }
                } else {
                    item(key = "edit") {
                        GhostlockActionCard(
                            title = stringResource(R.string.user_profile_edit),
                            icon = Icons.Filled.Edit,
                            onClick = { actions.onEditUserProfile(profile.name) },
                        )
                    }
                }
                item(key = "export") {
                    GhostlockActionCard(
                        title = stringResource(R.string.user_profile_export),
                        icon = Icons.Filled.Share,
                        onClick = { actions.onUserProfileExport(profile.name) },
                    )
                }
                item(key = "rename") {
                    GhostlockActionCard(
                        title = stringResource(R.string.user_profile_rename),
                        icon = Icons.Filled.Edit,
                        onClick = { actions.onUserProfileRename(profile.name) },
                    )
                }
                item(key = "delete") {
                    GhostlockActionCard(
                        title = stringResource(R.string.user_profile_delete),
                        icon = Icons.Filled.Delete,
                        tint = MaterialTheme.colorScheme.error,
                        onClick = { actions.onUserProfileDelete(profile.name) },
                    )
                }
            }
        }
    }
}

@Composable
private fun GhostlockActionCard(
    title: String,
    icon: ImageVector,
    onClick: () -> Unit,
    tint: Color = MaterialTheme.colorScheme.primary,
) {
    GhostlockCard(onClick = onClick, contentPadding = PaddingValues(horizontal = 16.dp, vertical = 14.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(
                modifier = Modifier
                    .size(38.dp),
                contentAlignment = Alignment.Center,
            ) {
                Surface(
                    shape = RoundedCornerShape(12.dp),
                    color = tint.copy(alpha = 0.14f),
                ) {
                    Icon(
                        imageVector = icon,
                        contentDescription = null,
                        tint = tint,
                        modifier = Modifier.padding(8.dp).size(19.dp),
                    )
                }
            }
            Spacer(Modifier.width(12.dp))
            Text(
                text = title,
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.titleSmall,
                fontWeight = FontWeight.SemiBold,
                color = if (tint == MaterialTheme.colorScheme.error) tint
                else MaterialTheme.colorScheme.onSurface,
            )
            Icon(
                imageVector = Icons.Filled.ChevronRight,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.size(20.dp),
            )
        }
    }
}

@Composable
internal fun GhostlockProfileOverrideScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    GhostlockPage(
        title = stringResource(R.string.override_title),
        onBack = actions::onCloseProfileOverrides,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "general-banner") {
                val source = buildList {
                    add(
                        stringResource(
                            R.string.loaded_profile,
                            state.activeBuiltinProfile ?: state.executionRelease,
                        ),
                    )
                    if (state.activeBuiltinProfile != null) {
                        add(stringResource(R.string.target_kernel, state.executionRelease))
                    }
                    state.activeUserProfile?.let {
                        add(stringResource(R.string.loaded_user_profile, it))
                    }
                    state.editTargetName?.let {
                        add(stringResource(R.string.editing_profile, it))
                    }
                }.joinToString("\n")
                GhostlockBanner(
                    text = source,
                    warning = state.activeBuiltinProfile != null,
                )
            }
            if (state.executionHasProfile) {
                item(key = "fields") {
                    GhostlockCard {
                        ExecutionEditor(state = state, actions = actions)
                    }
                }
            }
            item(key = "advanced") {
                GhostlockCard(onClick = actions::onOpenAdvancedOverrides) {
                    GhostlockNavRow(
                        title = stringResource(R.string.debug_profile_override),
                        summary = stringResource(R.string.debug_profile_override_summary),
                        icon = Icons.Filled.Tune,
                        onClick = actions::onOpenAdvancedOverrides,
                    )
                }
            }
            item(key = "actions") {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    if (state.editTargetName == null) {
                        GhostlockBanner(
                            text = stringResource(R.string.builtin_edit_save_hint),
                            warning = true,
                        )
                    }
                    Button(
                        onClick = actions::onSaveProfileEdits,
                        enabled = state.editTargetName != null,
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(52.dp),
                        shape = RoundedCornerShape(16.dp),
                    ) {
                        Icon(Icons.Filled.Save, contentDescription = null, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(8.dp))
                        Text(
                            stringResource(R.string.profile_save),
                            fontWeight = FontWeight.Bold,
                        )
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        OutlinedActionButton(
                            text = stringResource(R.string.profile_save_as),
                            icon = Icons.Filled.Save,
                            onClick = actions::onSaveProfileAs,
                            modifier = Modifier.weight(1f),
                        )
                        OutlinedActionButton(
                            text = stringResource(R.string.override_export),
                            icon = Icons.Filled.Share,
                            onClick = actions::onExportProfileEdits,
                            modifier = Modifier.weight(1f),
                        )
                    }
                    OutlinedActionButton(
                        text = stringResource(R.string.profile_revert),
                        icon = Icons.Filled.ArrowDropDown,
                        onClick = actions::onRevertProfileEdits,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
        }
    }
}

@Composable
private fun OutlinedActionButton(
    text: String,
    icon: ImageVector,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    Surface(
        onClick = onClick,
        modifier = modifier,
        shape = RoundedCornerShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceContainerHigh,
        border = androidx.compose.foundation.BorderStroke(
            1.dp,
            MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f),
        ),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 13.dp),
            horizontalArrangement = Arrangement.Center,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                modifier = Modifier.size(17.dp),
                tint = MaterialTheme.colorScheme.primary,
            )
            Spacer(Modifier.width(7.dp))
            Text(
                text = text,
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.onSurface,
                maxLines = 1,
            )
        }
    }
}

@Composable
internal fun GhostlockBuiltinScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    GhostlockPage(
        title = stringResource(R.string.load_builtin_profile),
        onBack = actions::onCloseBuiltinProfiles,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "local-kernel") {
                GhostlockBanner(
                    title = stringResource(R.string.ghostlock_this_device),
                    text = stringResource(R.string.local_kernel, state.kernelRelease),
                )
            }
            if (state.activeBuiltinProfile == null && state.activeUserProfile == null &&
                !state.executionHasProfile
            ) {
                item(key = "auto-no-match") {
                    GhostlockBanner(
                        text = stringResource(R.string.builtin_auto_no_match),
                        warning = true,
                    )
                }
            }
            item(key = "immutable-notice") {
                GhostlockBanner(text = stringResource(R.string.builtin_immutable_notice))
            }
            item(key = "auto") {
                BuiltinProfileRow(
                    title = stringResource(R.string.load_builtin_auto),
                    selected = state.activeUserProfile == null &&
                        state.activeBuiltinProfile == null,
                    onClick = { actions.onSelectBuiltinProfile(null) },
                )
            }
            if (state.builtinTemplates.isNotEmpty()) {
                item(key = "templates-title") {
                    GhostlockSectionLabel(
                        text = stringResource(R.string.templates_section),
                        modifier = Modifier.padding(top = 6.dp, start = 4.dp),
                    )
                }
                items(state.builtinTemplates, key = { "template:$it" }) { release ->
                    BuiltinProfileRow(
                        title = release,
                        selected = state.activeUserProfile == null &&
                            state.activeBuiltinProfile == release,
                        onClick = { actions.onSelectBuiltinProfile(release) },
                    )
                }
            }
            if (state.builtinProfiles.isNotEmpty()) {
                item(key = "kernels-title") {
                    GhostlockSectionLabel(
                        text = stringResource(R.string.kernels_section),
                        modifier = Modifier.padding(top = 6.dp, start = 4.dp),
                    )
                }
                items(state.builtinProfiles, key = { "kernel:$it" }) { release ->
                    BuiltinProfileRow(
                        title = release,
                        selected = state.activeUserProfile == null &&
                            state.activeBuiltinProfile == release,
                        onClick = { actions.onSelectBuiltinProfile(release) },
                    )
                }
            }
        }
    }
}

@Composable
private fun BuiltinProfileRow(
    title: String,
    selected: Boolean,
    onClick: () -> Unit,
) {
    GhostlockCard(
        onClick = onClick,
        contentPadding = PaddingValues(horizontal = 16.dp, vertical = 14.dp),
        containerColor = if (selected) MaterialTheme.colorScheme.primaryContainer
        else MaterialTheme.colorScheme.surfaceContainerHigh,
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = title,
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.bodyMedium,
                fontFamily = if (title.contains(".") && title.contains("-")) FontFamily.Monospace else null,
                fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
                color = if (selected) MaterialTheme.colorScheme.onPrimaryContainer
                else MaterialTheme.colorScheme.onSurface,
            )
            Spacer(Modifier.width(8.dp))
            Icon(
                imageVector = Icons.Filled.CheckCircle,
                contentDescription = null,
                tint = if (selected) MaterialTheme.colorScheme.primary
                else MaterialTheme.colorScheme.outline.copy(alpha = 0.4f),
                modifier = Modifier.size(20.dp),
            )
        }
    }
}

@Composable
internal fun GhostlockAdvancedOverrideScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    val expanded = remember { mutableStateMapOf<String, Boolean>() }
    GhostlockPage(
        title = stringResource(R.string.debug_profile_override),
        onBack = actions::onCloseAdvancedOverrides,
    ) { paddingValues ->
        GhostlockAdvancedLazy(paddingValues) {
            item(key = "warning") {
                GhostlockBanner(
                    text = stringResource(R.string.debug_profile_override_warning),
                    warning = true,
                    title = stringResource(R.string.ghostlock_advanced_warning),
                )
            }
            if (state.profileAllowedRoutes.isNotEmpty()) {
                item(key = "route") {
                    GhostlockCard {
                        if (state.profileAllowedRoutes.size > 1) {
                            GhostlockDropdown(
                                title = stringResource(R.string.route_label),
                                options = listOf(stringResource(R.string.route_auto)) +
                                    state.profileAllowedRoutes,
                                selectedIndex = state.profileAllowedRoutes.indexOf(state.profileRoute) + 1,
                                onSelected = actions::onRouteChanged,
                            )
                        }
                        if (state.profileCapabilities.supportsFallbackRoute) {
                            if (state.profileAllowedRoutes.size > 1) {
                                HorizontalDivider(
                                    color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f),
                                )
                            }
                            GhostlockDropdown(
                                title = stringResource(R.string.fallback_label),
                                options = listOf(stringResource(R.string.fallback_none)) +
                                    state.profileAllowedRoutes,
                                selectedIndex = state.profileAllowedRoutes.indexOf(state.profileFallback) + 1,
                                onSelected = actions::onFallbackChanged,
                            )
                        }
                    }
                }
            }
            item(key = "release") {
                val source = buildList {
                    add(
                        stringResource(
                            R.string.loaded_profile,
                            state.activeBuiltinProfile ?: state.profileOverrideRelease,
                        ),
                    )
                    if (state.activeBuiltinProfile != null) {
                        add(stringResource(R.string.target_kernel, state.profileOverrideRelease))
                    }
                    state.activeUserProfile?.let {
                        add(stringResource(R.string.loaded_user_profile, it))
                    }
                }.joinToString("\n")
                GhostlockBanner(
                    text = source,
                    warning = state.activeBuiltinProfile != null,
                )
            }
            item(key = "tree") {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    ProfileTree(
                        nodes = state.profileOverrideRoots,
                        depth = 0,
                        editing = state.profileOverrideEditing,
                        invalidPaths = state.profileInvalidPaths,
                        expanded = expanded,
                        onToggle = { path, value -> expanded[path] = value },
                        onValueChange = actions::onProfileOverrideChanged,
                    )
                }
            }
            item(key = "actions") {
                OutlinedActionButton(
                    text = stringResource(R.string.profile_revert),
                    icon = Icons.Filled.ArrowDropDown,
                    onClick = actions::onRevertProfileEdits,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }
    }
}

@Composable
internal fun ExecutionEditor(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        for (field in state.executionFields) {
            val text = state.executionEditing[field.path] ?: field.value.toString()
            val invalid = isFieldInputInvalid(text) || field.path in state.profileInvalidPaths
            GhostlockTextField(
                value = text,
                onValueChange = { value -> actions.onExecutionFieldChanged(field.path, value) },
                label = fieldLabel(field.path, field.path.substringAfterLast('.')),
                isError = invalid,
                highlight = field.overridden,
            )
        }
    }
}

@Composable
private fun ProfileTree(
    nodes: List<ProfileFieldNode>,
    depth: Int,
    editing: Map<String, String>,
    invalidPaths: Set<String>,
    expanded: MutableMap<String, Boolean>,
    onToggle: (String, Boolean) -> Unit,
    onValueChange: (String, String) -> Unit,
) {
    nodes.forEach { node ->
        if (node.isGroup) {
            val isExpanded = expanded[node.path] ?: false
            val arrowRotation by animateFloatAsState(
                targetValue = if (isExpanded) 90f else 0f,
                label = "group-arrow",
            )
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = (depth * 10).dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                GhostlockCard(
                    onClick = { onToggle(node.path, !isExpanded) },
                    contentPadding = PaddingValues(horizontal = 16.dp, vertical = 13.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = node.name,
                            modifier = Modifier.weight(1f),
                            fontSize = if (depth == 0) 16.sp else 14.sp,
                            fontWeight = if (node.overridden) FontWeight.Bold
                            else FontWeight.SemiBold,
                            color = if (node.overridden) OverrideHighlight
                            else MaterialTheme.colorScheme.onSurface,
                        )
                        Icon(
                            imageVector = Icons.Filled.ChevronRight,
                            contentDescription = null,
                            tint = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier
                                .size(19.dp)
                                .rotate(arrowRotation),
                        )
                    }
                }
                AnimatedVisibility(
                    visible = isExpanded,
                    enter = expandVertically(),
                    exit = shrinkVertically(),
                ) {
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        ProfileTree(
                            nodes = node.children,
                            depth = depth + 1,
                            editing = editing,
                            invalidPaths = invalidPaths,
                            expanded = expanded,
                            onToggle = onToggle,
                            onValueChange = onValueChange,
                        )
                    }
                }
            }
        } else if (node.typedValue is FieldValue.BoolVal) {
            val currentText = editing[node.path]
            val boolValue = (node.typedValue as FieldValue.BoolVal).value
            val checked = when (currentText?.lowercase()) {
                "true", "1" -> true
                "false", "0" -> false
                else -> boolValue
            }
            GhostlockCard(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = (depth * 10).dp),
            ) {
                GhostlockSwitchRow(
                    title = fieldLabel(node.path, node.name),
                    summary = "",
                    checked = checked,
                    onCheckedChange = { enabled -> onValueChange(node.path, enabled.toString()) },
                )
            }
        } else {
            val text = editing[node.path].orEmpty()
            val invalid = (node.typedValue !is FieldValue.TextVal && isFieldInputInvalid(text)) ||
                node.path in invalidPaths
            GhostlockTextField(
                value = text,
                onValueChange = { value -> onValueChange(node.path, value) },
                label = fieldLabel(node.path, node.name),
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = (depth * 10).dp),
                isError = invalid,
                highlight = node.overridden,
            )
        }
    }
}
