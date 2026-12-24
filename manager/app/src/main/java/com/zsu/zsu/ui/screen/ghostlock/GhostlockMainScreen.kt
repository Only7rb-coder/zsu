package com.zsu.zsu.ui.screen.ghostlock

import android.graphics.Bitmap
import android.graphics.Canvas
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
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
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Bolt
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.ChevronRight
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.ContentCopy
import androidx.compose.material.icons.filled.ErrorOutline
import androidx.compose.material.icons.filled.Memory
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.RemoveCircleOutline
import androidx.compose.material.icons.filled.Security
import androidx.compose.material.icons.filled.Tune
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.zsu.zsu.R
import com.zsu.zsu.ghostlock.data.ManagerScanner
import com.zsu.zsu.ghostlock.data.profile.StrategyTier
import com.zsu.zsu.ghostlock.domain.model.ShizukuStatus
import com.zsu.zsu.ghostlock.domain.model.SupportState
import com.zsu.zsu.ghostlock.ui.DialogType
import com.zsu.zsu.ghostlock.ui.LSPrivilegeActions
import com.zsu.zsu.ghostlock.ui.LSPrivilegeUiState

@Composable
internal fun GhostlockMainScreen(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    GhostlockPage(title = stringResource(R.string.ghostlock_screen_title)) { paddingValues ->
        val contentPadding = PaddingValues(
            start = 16.dp,
            end = 16.dp,
            top = paddingValues.calculateTopPadding() + 8.dp,
            bottom = paddingValues.calculateBottomPadding() + 112.dp,
        )
        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = contentPadding,
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            item(key = "hero") {
                ActivationStatusCard(
                    supportState = state.supportState,
                    dirtyBootReason = state.dirtyBootReason,
                    genericCount = state.probeQueue.size,
                    supported = state.kernelSupported,
                    profileAvailable = state.executionHasProfile || state.probeQueue.isNotEmpty(),
                    profileValid = state.supportState == SupportState.GENERIC_AVAILABLE ||
                        state.profileInvalidPaths.isEmpty(),
                    shizukuEnabled = state.shizukuEnabled,
                    shizukuStatus = state.shizukuStatus,
                    onParametersClick = actions::onOpenParameters,
                    onShizukuClick = actions::onStatusClick,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            item(key = "run") {
                val dirtyBlocked = state.supportState == SupportState.DIRTY_REBOOT_REQUIRED
                val genericRunnable = state.supportState == SupportState.GENERIC_AVAILABLE &&
                    state.probeQueue.isNotEmpty()
                val runnable = !dirtyBlocked &&
                    (genericRunnable || (state.kernelSupported && state.executionHasProfile)) &&
                    (!state.shizukuEnabled || state.shizukuStatus == ShizukuStatus.READY)
                RunButton(
                    running = state.running,
                    supported = runnable,
                    profileValid = !dirtyBlocked &&
                        (genericRunnable || state.profileInvalidPaths.isEmpty()),
                    labelRes = R.string.action_run,
                    onClick = actions::onRun,
                    onBlockedClick = actions::onProfileInvalid,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            item(key = "device") {
                DeviceInfoCard(
                    deviceName = state.deviceName,
                    socName = state.socName,
                    kernelRelease = state.kernelRelease,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            item(key = "controls") {
                ControlPanel(
                    state = state,
                    actions = actions,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }
    }
}

@Composable
private fun ActivationStatusCard(
    supportState: SupportState,
    dirtyBootReason: String?,
    genericCount: Int,
    supported: Boolean,
    profileAvailable: Boolean,
    profileValid: Boolean,
    shizukuEnabled: Boolean,
    shizukuStatus: ShizukuStatus,
    onParametersClick: () -> Unit,
    onShizukuClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val scheme = MaterialTheme.colorScheme
    val dirtyReboot = supportState == SupportState.DIRTY_REBOOT_REQUIRED
    val genericMode = supportState == SupportState.GENERIC_AVAILABLE
    val accessReady = !shizukuEnabled || shizukuStatus == ShizukuStatus.READY
    val ready = !dirtyReboot && supported && profileAvailable && profileValid && accessReady
    val missing = !dirtyReboot && (!supported || !profileAvailable)

    val container: Color
    val accent: Color
    val titleRes: Int
    val icon: ImageVector
    when {
        dirtyReboot -> {
            container = scheme.errorContainer
            accent = scheme.error
            titleRes = R.string.kernel_dirty_reboot_title
            icon = Icons.Filled.ErrorOutline
        }

        ready && genericMode -> {
            container = scheme.primaryContainer
            accent = scheme.primary
            titleRes = R.string.kernel_generic_available
            icon = Icons.Filled.Bolt
        }

        ready -> {
            container = scheme.secondaryContainer
            accent = scheme.secondary
            titleRes = R.string.kernel_supported
            icon = Icons.Filled.CheckCircle
        }

        missing -> {
            container = scheme.errorContainer
            accent = scheme.error
            titleRes = if (!supported) R.string.kernel_unsupported else R.string.kernel_profile_required
            icon = Icons.Filled.RemoveCircleOutline
        }

        else -> {
            container = scheme.tertiaryContainer
            accent = scheme.tertiary
            titleRes = if (!profileValid) R.string.kernel_profile_invalid else R.string.shizuku_label
            icon = Icons.Filled.ErrorOutline
        }
    }

    val summaryText = when {
        dirtyReboot -> buildString {
            append(stringResource(R.string.kernel_dirty_reboot_summary))
            if (!dirtyBootReason.isNullOrBlank()) {
                append(" (").append(dirtyBootReason).append(')')
            }
        }

        ready && genericMode ->
            stringResource(R.string.kernel_generic_available_summary, genericCount.coerceAtLeast(1))

        ready && shizukuEnabled -> stringResource(R.string.kernel_profile_ready_shizuku)
        ready -> stringResource(R.string.kernel_profile_ready)
        !supported -> stringResource(R.string.kernel_unsupported_summary)
        !profileAvailable -> stringResource(R.string.kernel_profile_required_summary)
        !profileValid -> stringResource(R.string.kernel_profile_invalid_summary)
        shizukuStatus == ShizukuStatus.PERMISSION_REQUIRED ->
            stringResource(R.string.shizuku_status_permission_required)

        else -> stringResource(R.string.shizuku_status_not_running)
    }
    val onClick = when {
        dirtyReboot -> onParametersClick
        supported && profileAvailable && profileValid && !accessReady -> onShizukuClick
        else -> onParametersClick
    }

    val shape = RoundedCornerShape(28.dp)
    Box(
        modifier = modifier
            .clip(shape)
            .background(
                Brush.linearGradient(
                    listOf(
                        container,
                        container.copy(alpha = 0.78f),
                    ),
                ),
            )
            .clickable(onClick = onClick),
    ) {
        Icon(
            imageVector = icon,
            contentDescription = null,
            tint = accent.copy(alpha = 0.14f),
            modifier = Modifier
                .align(Alignment.BottomEnd)
                .padding(end = 10.dp, bottom = 4.dp)
                .size(132.dp),
        )
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 20.dp, vertical = 18.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Surface(
                    shape = RoundedCornerShape(10.dp),
                    color = accent.copy(alpha = 0.18f),
                    contentColor = accent,
                ) {
                    Icon(
                        imageVector = icon,
                        contentDescription = null,
                        modifier = Modifier.padding(7.dp).size(18.dp),
                    )
                }
                Spacer(Modifier.width(10.dp))
                Text(
                    text = stringResource(R.string.ghostlock_brand_eyebrow),
                    style = MaterialTheme.typography.labelSmall,
                    letterSpacing = 1.4.sp,
                    fontWeight = FontWeight.Bold,
                    color = accent,
                )
            }
            Column(
                modifier = Modifier.padding(end = 48.dp),
                verticalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Text(
                    text = stringResource(titleRes),
                    style = MaterialTheme.typography.headlineSmall,
                    fontWeight = FontWeight.ExtraBold,
                    color = scheme.onSurface,
                )
                Text(
                    text = summaryText,
                    style = MaterialTheme.typography.bodyMedium,
                    color = scheme.onSurface.copy(alpha = 0.78f),
                )
            }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.padding(top = 2.dp),
            ) {
                Text(
                    text = stringResource(
                        if (ready) R.string.ghostlock_status_ready_hint
                        else R.string.ghostlock_status_details_hint,
                    ),
                    style = MaterialTheme.typography.labelMedium,
                    color = accent,
                )
                Icon(
                    imageVector = Icons.Filled.ChevronRight,
                    contentDescription = null,
                    tint = accent,
                    modifier = Modifier.size(18.dp),
                )
            }
        }
    }
}

@Composable
private fun DeviceInfoCard(
    deviceName: String,
    socName: String,
    kernelRelease: String,
    modifier: Modifier = Modifier,
) {
    GhostlockCard(modifier = modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(
                modifier = Modifier
                    .size(36.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = Icons.Filled.Memory,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp),
                )
            }
            Spacer(Modifier.width(10.dp))
            GhostlockSectionLabel(text = stringResource(R.string.ghostlock_device_section))
        }
        SelectionContainer {
            Column(
                modifier = Modifier.fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                DeviceInfoItem(
                    title = stringResource(R.string.device_label),
                    value = deviceName,
                )
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))
                DeviceInfoItem(
                    title = stringResource(R.string.soc_label),
                    value = socName,
                )
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))
                DeviceInfoItem(
                    title = stringResource(R.string.kernel_label),
                    value = kernelRelease,
                    mono = true,
                )
            }
        }
    }
}

@Composable
private fun DeviceInfoItem(
    title: String,
    value: String,
    modifier: Modifier = Modifier,
    mono: Boolean = false,
) {
    Column(modifier = modifier) {
        Text(
            text = title.uppercase(),
            style = MaterialTheme.typography.labelSmall,
            letterSpacing = 0.9.sp,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Text(
            text = value,
            modifier = Modifier.padding(top = 3.dp),
            style = MaterialTheme.typography.bodyMedium,
            fontFamily = if (mono) FontFamily.Monospace else null,
            fontWeight = FontWeight.Medium,
            color = MaterialTheme.colorScheme.onSurface,
        )
    }
}

@Composable
private fun ControlPanel(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        GhostlockCard {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(
                    modifier = Modifier
                        .size(36.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(MaterialTheme.colorScheme.secondary.copy(alpha = 0.16f)),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.Filled.Tune,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.secondary,
                        modifier = Modifier.size(20.dp),
                    )
                }
                Spacer(Modifier.width(10.dp))
                GhostlockSectionLabel(text = stringResource(R.string.ghostlock_controls_section))
            }

            val runnableStrategies = state.strategies.filter { it.runnable }
            if (runnableStrategies.size > 1 ||
                runnableStrategies.any { it.tier != StrategyTier.EXACT_VERIFIED }
            ) {
                val strategyOptions = buildList {
                    add(stringResource(R.string.strategy_auto, runnableStrategies.size))
                    runnableStrategies.forEach { add(it.title) }
                }
                val selectedIdx = state.selectedStrategyId?.let { id ->
                    val idx = runnableStrategies.indexOfFirst { it.id == id }
                    if (idx >= 0) idx + 1 else 0
                } ?: 0
                GhostlockDropdown(
                    title = stringResource(R.string.strategy_label),
                    options = strategyOptions,
                    selectedIndex = selectedIdx,
                    onSelected = actions::onStrategySelected,
                )
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))
            }

            val chosenLabel = state.managerCandidates
                .firstOrNull { it.packageName == state.selectedManagerPackage }
                ?.label
                ?: state.selectedManagerPackage
            GhostlockNavRow(
                title = stringResource(R.string.manager_label),
                summary = chosenLabel ?: stringResource(R.string.manager_summary_auto),
                icon = Icons.Filled.Security,
                onClick = actions::onOpenManagerPicker,
            )

            if (state.activeCapabilities.needsCpuPair && state.cpuPairLabels.isNotEmpty()) {
                val customPair = state.customCpuPair
                val customSummary = customPair?.let {
                    stringResource(
                        R.string.cpu_pair_custom,
                        "${it.primary}, ${it.consumer}",
                    )
                }
                GhostlockDropdown(
                    title = stringResource(R.string.cpu_pair_label),
                    options = state.cpuPairLabels,
                    selectedIndex = if (customPair == null) state.cpuPairIndex else -1,
                    summary = customSummary,
                    enabled = customPair == null,
                    onSelected = actions::onCpuPairSelected,
                )
            }

            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))

            GhostlockSwitchRow(
                title = stringResource(R.string.safe_mode_label),
                summary = stringResource(R.string.safe_mode_summary),
                checked = state.safeModeEnabled,
                onCheckedChange = actions::onSafeModeChanged,
            )

            GhostlockSwitchRow(
                title = stringResource(R.string.shizuku_label),
                summary = stringResource(
                    when {
                        !state.shizukuEnabled -> R.string.shizuku_summary
                        state.shizukuStatus == ShizukuStatus.READY -> R.string.shizuku_status_ready
                        state.shizukuStatus == ShizukuStatus.PERMISSION_REQUIRED ->
                            R.string.shizuku_status_permission_required

                        state.shizukuStatus == ShizukuStatus.NOT_RUNNING ->
                            R.string.shizuku_status_not_running

                        else -> R.string.shizuku_status_checking
                    },
                ),
                checked = state.shizukuEnabled,
                onCheckedChange = actions::onShizukuChanged,
            )
        }

        GhostlockCard(onClick = actions::onOpenAdvanced) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(
                    modifier = Modifier
                        .size(42.dp)
                        .clip(RoundedCornerShape(14.dp))
                        .background(MaterialTheme.colorScheme.tertiary.copy(alpha = 0.16f)),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.Filled.Tune,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.tertiary,
                        modifier = Modifier.size(22.dp),
                    )
                }
                Spacer(Modifier.width(12.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = stringResource(R.string.advanced_settings),
                        style = MaterialTheme.typography.titleSmall,
                        fontWeight = FontWeight.Bold,
                    )
                    Text(
                        text = stringResource(R.string.advanced_settings_summary),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Icon(
                    imageVector = Icons.Filled.ChevronRight,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.size(20.dp),
                )
            }
        }
    }
}

@Composable
private fun RunButton(
    running: Boolean,
    supported: Boolean,
    profileValid: Boolean,
    labelRes: Int,
    onClick: () -> Unit,
    onBlockedClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val canRun = supported && profileValid && !running
    Box(modifier = modifier) {
        Button(
            onClick = onClick,
            enabled = canRun,
            modifier = Modifier
                .fillMaxWidth()
                .height(58.dp),
            shape = RoundedCornerShape(18.dp),
            colors = ButtonDefaults.buttonColors(
                containerColor = MaterialTheme.colorScheme.primary,
                contentColor = MaterialTheme.colorScheme.onPrimary,
                disabledContainerColor = MaterialTheme.colorScheme.surfaceContainerHighest,
                disabledContentColor = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f),
            ),
        ) {
            if (running) {
                CircularProgressIndicator(
                    modifier = Modifier.size(20.dp),
                    strokeWidth = 2.5.dp,
                    color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f),
                )
                Spacer(Modifier.width(10.dp))
            } else {
                Icon(
                    imageVector = Icons.Filled.PlayArrow,
                    contentDescription = null,
                    modifier = Modifier.size(22.dp),
                )
                Spacer(Modifier.width(8.dp))
            }
            Text(
                text = stringResource(if (running) R.string.action_running else labelRes),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.Bold,
            )
        }
        if (!running && !canRun) {
            Box(
                modifier = Modifier
                    .matchParentSize()
                    .clip(RoundedCornerShape(18.dp))
                    .clickable(onClick = onBlockedClick),
            )
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun GhostlockOverlays(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    if (state.executionSheetVisible) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = {
                if (state.executionSheetDismissible) actions.onCloseExecutionSheet()
            },
            sheetState = sheetState,
            containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
            shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
            dragHandle = {
                Surface(
                    modifier = Modifier
                        .padding(top = 10.dp, bottom = 4.dp)
                        .size(width = 42.dp, height = 4.dp),
                    shape = RoundedCornerShape(2.dp),
                    color = MaterialTheme.colorScheme.outline.copy(alpha = 0.55f),
                ) {}
            },
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp)
                    .padding(bottom = 24.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        text = stringResource(R.string.log_title),
                        modifier = Modifier.weight(1f),
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Bold,
                    )
                    IconButton(onClick = actions::onCopyLogs) {
                        Icon(
                            imageVector = Icons.Filled.ContentCopy,
                            contentDescription = stringResource(R.string.action_copy),
                        )
                    }
                    IconButton(
                        enabled = state.executionSheetDismissible,
                        onClick = actions::onCloseExecutionSheet,
                    ) {
                        Icon(
                            imageVector = Icons.Filled.Close,
                            contentDescription = stringResource(R.string.action_close),
                        )
                    }
                }
                Spacer(Modifier.height(10.dp))
                GhostlockLogPanel(
                    lines = state.logLines,
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(min = 260.dp, max = 520.dp),
                )
            }
        }
    }

    if (state.managerPickerVisible) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = actions::onCloseManagerPicker,
            sheetState = sheetState,
            containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
            shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
        ) {
            var showAll by remember { mutableStateOf(false) }
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 20.dp)
                    .padding(bottom = 24.dp),
            ) {
                Text(
                    text = stringResource(R.string.manager_picker_title),
                    style = MaterialTheme.typography.titleLarge,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.padding(bottom = 10.dp),
                )
                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(max = 480.dp)
                        .selectableGroup(),
                ) {
                    item {
                        ManagerPickerRow(
                            title = stringResource(R.string.manager_summary_auto),
                            subtitle = null,
                            icon = null,
                            selected = state.selectedManagerPackage == null,
                        ) { actions.onManagerSelected(null) }
                    }
                    if (state.managerCandidates.isEmpty()) {
                        item {
                            Text(
                                text = stringResource(R.string.manager_picker_empty),
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(vertical = 24.dp),
                                textAlign = TextAlign.Center,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                    } else {
                        val compatible = state.managerCandidates.filter { it.hasKsud }
                        val incompatible = state.managerCandidates.filterNot { it.hasKsud }
                        val visibleIncompatible = if (showAll) incompatible else emptyList()
                        items(compatible, key = { it.packageName }) { candidate ->
                            ManagerPickerRow(
                                title = candidate.label,
                                subtitle = candidate.packageName,
                                icon = candidate,
                                selected = state.selectedManagerPackage == candidate.packageName,
                            ) { actions.onManagerSelected(candidate.packageName) }
                        }
                        items(visibleIncompatible, key = { it.packageName }) { candidate ->
                            ManagerPickerRow(
                                title = candidate.label,
                                subtitle = stringResource(R.string.manager_no_ksud),
                                icon = candidate,
                                selected = state.selectedManagerPackage == candidate.packageName,
                                muted = true,
                            ) { actions.onManagerSelected(candidate.packageName) }
                        }
                        if (incompatible.isNotEmpty()) {
                            item {
                                TextButton(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(top = 8.dp, bottom = 4.dp),
                                    onClick = { showAll = !showAll },
                                ) {
                                    Text(
                                        stringResource(
                                            if (showAll) R.string.manager_hide_all
                                            else R.string.manager_show_all,
                                        ),
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    GhostlockDialogHost(state = state, actions = actions)
    GhostlockOverwriteDialog(state = state, actions = actions)
    GhostlockDeleteProfileDialog(state = state, actions = actions)
}

@Composable
private fun ManagerPickerRow(
    title: String,
    subtitle: String?,
    icon: ManagerScanner.Candidate?,
    selected: Boolean,
    muted: Boolean = false,
    onClick: () -> Unit,
) {
    val context = LocalContext.current
    val pm = context.packageManager
    val imageBitmap = remember(icon) {
        icon?.let { candidate ->
            runCatching {
                val drawable = pm.getApplicationIcon(candidate.packageName)
                val width = maxOf(drawable.intrinsicWidth, 1)
                val height = maxOf(drawable.intrinsicHeight, 1)
                Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).also { bitmap ->
                    drawable.setBounds(0, 0, width, height)
                    drawable.draw(Canvas(bitmap))
                }
            }.getOrNull()
        }?.asImageBitmap()
    }
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .selectable(
                selected = selected,
                role = Role.RadioButton,
                onClick = onClick,
            )
            .padding(horizontal = 8.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (imageBitmap != null) {
            Image(
                bitmap = imageBitmap,
                contentDescription = null,
                modifier = Modifier
                    .size(40.dp)
                    .clip(RoundedCornerShape(11.dp)),
            )
        } else {
            Box(
                modifier = Modifier
                    .size(40.dp)
                    .clip(RoundedCornerShape(11.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = Icons.Filled.Security,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(21.dp),
                )
            }
        }
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f)) {
            Text(
                text = title,
                style = MaterialTheme.typography.titleSmall,
                color = if (muted) MaterialTheme.colorScheme.onSurfaceVariant
                else MaterialTheme.colorScheme.onSurface,
            )
            if (subtitle != null) {
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        if (selected) {
            Spacer(Modifier.width(8.dp))
            Icon(
                imageVector = Icons.Filled.CheckCircle,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary,
                modifier = Modifier.size(21.dp),
            )
        }
    }
}

@Composable
private fun GhostlockDialogHost(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    if (!state.dialogVisible || state.dialogType == DialogType.NONE) return
    val uriHandler = LocalUriHandler.current
    GhostlockDialog(
        title = if (state.dialogTitleRes == 0) null else stringResource(state.dialogTitleRes),
        onDismiss = actions::onDialogDismiss,
        dismissLabel = if (state.dialogType == DialogType.LIST ||
            state.dialogType == DialogType.INPUT ||
            state.dialogType == DialogType.CONFIRM
        ) {
            stringResource(R.string.cancel)
        } else {
            null
        },
    ) {
        when (state.dialogType) {
            DialogType.LIST -> {
                val items = state.dialogItems.ifEmpty {
                    state.dialogItemResIds.map { stringResource(it) }
                }
                items.forEachIndexed { index, item ->
                    Surface(
                        onClick = { actions.onDialogItemSelected(index) },
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(14.dp),
                        color = MaterialTheme.colorScheme.surfaceContainerHighest,
                    ) {
                        Text(
                            text = if (index == state.dialogCurrentItemIndex) {
                                stringResource(R.string.export_current_marker, item)
                            } else {
                                item
                            },
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 13.dp),
                            style = MaterialTheme.typography.bodyMedium,
                            fontWeight = FontWeight.Medium,
                        )
                    }
                }
            }

            DialogType.INPUT -> {
                GhostlockTextField(
                    value = state.dialogInput,
                    onValueChange = actions::onDialogInputChange,
                    label = stringResource(state.dialogMessageRes),
                )
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 8.dp),
                ) {
                    TextButton(
                        modifier = Modifier.weight(1f),
                        onClick = actions::onDialogDismiss,
                    ) {
                        Text(stringResource(R.string.cancel))
                    }
                    Spacer(Modifier.width(12.dp))
                    Button(
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(14.dp),
                        onClick = { actions.onDialogConfirm(state.dialogInput) },
                    ) {
                        Text(
                            stringResource(state.dialogConfirmLabelRes),
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            }

            DialogType.CONFIRM -> {
                Text(
                    text = stringResource(state.dialogMessageRes),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 8.dp),
                ) {
                    TextButton(
                        modifier = Modifier.weight(1f),
                        onClick = actions::onDialogDismiss,
                    ) {
                        Text(stringResource(R.string.cancel))
                    }
                    Spacer(Modifier.width(12.dp))
                    Button(
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(14.dp),
                        onClick = { actions.onDialogConfirm("") },
                    ) {
                        Text(
                            stringResource(R.string.w3_shizuku_hint_enable),
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            }

            DialogType.NOTICE -> {
                Text(
                    text = stringResource(state.dialogMessageRes),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 8.dp),
                ) {
                    state.dialogDocUrl?.let { docUrl ->
                        TextButton(
                            modifier = Modifier.weight(1f),
                            onClick = { uriHandler.openUri(docUrl) },
                        ) {
                            Text(stringResource(R.string.dialog_open_guide))
                        }
                        Spacer(Modifier.width(12.dp))
                    }
                    Button(
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(14.dp),
                        onClick = actions::onDialogDismiss,
                    ) {
                        Text(
                            stringResource(R.string.dialog_dismiss),
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            }

            DialogType.NONE -> Unit
        }
    }
}

@Composable
private fun GhostlockOverwriteDialog(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    if (!state.overwriteDialogVisible) return
    GhostlockDialog(
        title = stringResource(R.string.overwrite_title),
        onDismiss = actions::onOverwriteDismiss,
        dismissLabel = stringResource(R.string.cancel),
    ) {
        Text(
            text = stringResource(R.string.overwrite_message, state.overwriteMessage),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = 8.dp),
        ) {
            TextButton(
                modifier = Modifier.weight(1f),
                onClick = actions::onOverwriteDismiss,
            ) {
                Text(stringResource(R.string.cancel))
            }
            Spacer(Modifier.width(12.dp))
            Button(
                modifier = Modifier.weight(1f),
                shape = RoundedCornerShape(14.dp),
                onClick = actions::onOverwriteConfirm,
            ) {
                Text(
                    stringResource(R.string.overwrite_yes),
                    fontWeight = FontWeight.Bold,
                )
            }
        }
    }
}

@Composable
private fun GhostlockDeleteProfileDialog(
    state: LSPrivilegeUiState,
    actions: LSPrivilegeActions,
) {
    val deleteTarget = state.userProfileDeleteTarget ?: return
    GhostlockDialog(
        title = stringResource(R.string.user_profile_delete_title),
        onDismiss = actions::onUserProfileDeleteDismiss,
        icon = Icons.Filled.Warning,
    ) {
        Text(
            text = stringResource(R.string.user_profile_delete_message, deleteTarget),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = 8.dp),
        ) {
            TextButton(
                modifier = Modifier.weight(1f),
                onClick = actions::onUserProfileDeleteDismiss,
            ) {
                Text(stringResource(R.string.cancel))
            }
            Spacer(Modifier.width(12.dp))
            Button(
                modifier = Modifier.weight(1f),
                shape = RoundedCornerShape(14.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = MaterialTheme.colorScheme.error,
                    contentColor = MaterialTheme.colorScheme.onError,
                ),
                onClick = actions::onUserProfileDeleteConfirm,
            ) {
                Text(
                    stringResource(R.string.user_profile_delete),
                    fontWeight = FontWeight.Bold,
                )
            }
        }
    }
}
