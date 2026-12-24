package com.zsu.zsu.ui.screen

import androidx.core.net.toUri
import androidx.compose.foundation.Image
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.border
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.ui.draw.clip
import androidx.compose.ui.layout.ContentScale
import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.content.pm.ShortcutInfo
import android.os.Build
import android.os.PowerManager
import android.system.Os
import android.widget.Toast
import androidx.annotation.StringRes
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.*
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material.icons.automirrored.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.LocalContext
import com.zsu.zsu.ui.util.safeOpenUri
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.verticalScroll
import kotlinx.coroutines.flow.collect
import kotlinx.coroutines.flow.distinctUntilChanged
import androidx.core.content.pm.PackageInfoCompat
import androidx.core.content.pm.ShortcutInfoCompat
import androidx.core.content.pm.ShortcutManagerCompat
import androidx.core.graphics.drawable.IconCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.viewmodel.compose.viewModel
import coil.compose.AsyncImage
import coil.request.ImageRequest
import com.dergoogler.mmrl.ui.component.LabelItem
import com.dergoogler.mmrl.ui.component.LabelItemDefaults
import com.dergoogler.mmrl.ui.component.text.TextRow
import com.ramcosta.composedestinations.annotation.Destination
import com.ramcosta.composedestinations.annotation.RootGraph
import com.ramcosta.composedestinations.generated.NavGraphs
import com.ramcosta.composedestinations.generated.destinations.GhostlockScreenDestination
import com.ramcosta.composedestinations.generated.destinations.InstallScreenDestination
import com.ramcosta.composedestinations.generated.destinations.ModuleScreenDestination
import com.ramcosta.composedestinations.generated.destinations.SettingScreenDestination
import com.ramcosta.composedestinations.generated.destinations.SuperUserScreenDestination
import com.ramcosta.composedestinations.navigation.DestinationsNavigator
import com.zsu.zsu.*
import com.zsu.zsu.R
import com.zsu.zsu.jailbreak.JailbreakMode
import com.zsu.zsu.ui.component.AuroraBackground
import com.zsu.zsu.ui.component.rememberConfirmDialog
import com.zsu.zsu.ui.theme.ORANGE
import com.zsu.zsu.ui.util.*
import com.zsu.zsu.ui.webui.WebUIActivity
import com.zsu.zsu.ui.util.restartActivity
import com.zsu.zsu.ui.util.module.LatestVersionInfo
import com.zsu.zsu.ui.viewmodel.ModuleViewModel
import com.zsu.zsu.ui.LocalScrollState 
import com.zsu.zsu.ui.screen.BottomBarDestination
import com.zsu.zsu.ui.trackScroll 
import com.zsu.zsu.ui.rememberScrollConnection
import java.util.*
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private data class HomeStatusProbe(
    val detectedKernelVersion: Int? = null,
    val isManager: Boolean = false,
    val rootPresent: Boolean = false,
    val managerReady: Boolean = false,
    val requiresNewKernel: Boolean = false,
    val uapiMismatch: Boolean = false,
    val lkmMode: Boolean? = null,
    val safeMode: Boolean = false,
    val lateLoadMode: Boolean = false,
    val suCompatDisabled: Boolean = false,
    val ksuVersionTag: String? = null,
    val kernelUAPIVersion: Int? = null,
    val managerUAPIVersion: Int = 0
)

@Composable
private fun rememberHomeStatusProbe(refreshKey: Int): HomeStatusProbe {
    val probe by produceState(initialValue = HomeStatusProbe(), key1 = refreshKey) {
        value = withContext(Dispatchers.IO) {
            val detected = runCatching { Natives.version }
                .getOrDefault(-1)
                .takeIf { it > 0 }
            val manager = detected != null && runCatching { Natives.isManager }.getOrDefault(false)
            val requiresNewKernel = if (detected != null) {
                runCatching { Natives.requireNewKernel() }.getOrDefault(false)
            } else {
                false
            }
            HomeStatusProbe(
                detectedKernelVersion = detected,
                isManager = manager,
                rootPresent = runCatching { rootAvailable() }.getOrDefault(false),
                managerReady = !requiresNewKernel,
                requiresNewKernel = requiresNewKernel,
                uapiMismatch = if (detected != null) {
                    runCatching { Natives.checkUAPIMismatch() }.getOrDefault(false)
                } else {
                    false
                },
                lkmMode = if (detected != null) runCatching { Natives.isLkmMode }.getOrNull() else null,
                safeMode = if (detected != null) runCatching { Natives.isSafeMode }.getOrDefault(false) else false,
                lateLoadMode = if (detected != null) runCatching { Natives.isLateLoadMode }.getOrDefault(false) else false,
                suCompatDisabled = if (manager) runCatching { !Natives.isSuEnabled() }.getOrDefault(false) else false,
                ksuVersionTag = if (detected != null) runCatching { Natives.getVersionTag() }.getOrNull() else null,
                kernelUAPIVersion = if (detected != null) runCatching { Natives.kernelUAPIVersion }.getOrNull() else null,
                managerUAPIVersion = runCatching { Natives.managerUAPIVersion }.getOrDefault(0)
            )
        }
    }
    return probe
}

@OptIn(ExperimentalMaterial3Api::class)
@Destination<RootGraph>(start = true)
@Composable
fun HomeScreen(navigator: DestinationsNavigator) {
    // Keep expensive JNI/root probes off the render path, but refresh them when
    // Home resumes so install, disguise, and driver changes are reflected.
    val lifecycleOwner = LocalLifecycleOwner.current
    var refreshKey by remember { mutableIntStateOf(0) }
    DisposableEffect(lifecycleOwner) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) refreshKey++
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }
    val statusProbe = rememberHomeStatusProbe(refreshKey)
    val kernelVersion = remember { getKernelVersion() }
    val topAppBarState = rememberTopAppBarState()
    val scrollBehavior = TopAppBarDefaults.pinnedScrollBehavior(topAppBarState)

    // Kernel presence and manager authorization are separate states. A freshly
    // flashed boot image can expose the driver before the installed APK is
    // recognized as the trusted manager, so never report that state as
    // "not installed".
    val detectedKernelVersion = statusProbe.detectedKernelVersion
    val isManager = statusProbe.isManager
    val rootPresent = statusProbe.rootPresent
    val managerReady = statusProbe.managerReady
    val fullFeatured = isManager && managerReady && rootPresent
    val ksuVersion = detectedKernelVersion
    val ksuVersionTag = statusProbe.ksuVersionTag
    val kernelUAPIVersion = statusProbe.kernelUAPIVersion
    val managerUAPIVersion = statusProbe.managerUAPIVersion
    val requiresNewKernel = statusProbe.requiresNewKernel
    val uapiMismatch = statusProbe.uapiMismatch
    val lkmMode = statusProbe.lkmMode
    val safeMode = statusProbe.safeMode
    val lateLoadMode = statusProbe.lateLoadMode
    val suCompatDisabled = statusProbe.suCompatDisabled

    val context = LocalContext.current
    val prefs = remember(context) { context.getSharedPreferences("settings", Context.MODE_PRIVATE) }
    val developerOptionsEnabled = remember { prefs.getBoolean("enable_developer_options", false) }
    val jailbreakSupported = remember(ksuVersion, kernelVersion) {
        ksuVersion == null && kernelVersion.isGKI() &&
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && getSelinuxEnforce() == false
    }
    var jailbreakLaunching by rememberSaveable { mutableStateOf(false) }
    val jailbreakScope = rememberCoroutineScope()
    
    // Get scroll state for bottom bar tracking. Keep content padding stable while
    // the bar animates so hiding/showing it does not remeasure the whole Home tree.
    val bottomBarScrollState = LocalScrollState.current
    val navBarPadding = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding() + 112.dp
    
    // Create scroll connection for bottom bar
    val bottomBarScrollConnection = if (bottomBarScrollState != null) {
        rememberScrollConnection(
            isScrollingDown = bottomBarScrollState.isScrollingDown,
            scrollOffset = bottomBarScrollState.scrollOffset,
            previousScrollOffset = bottomBarScrollState.previousScrollOffset,
            threshold = 30f
        )
    } else null

    Scaffold(
        containerColor = Color.Transparent,
        topBar = {
            TopBar(
                kernelVersion,
                ksuVersion,
                onInstallClick = {
                    navigator.navigate(InstallScreenDestination)
                },
                scrollBehavior = scrollBehavior
            )
        },
        contentWindowInsets = WindowInsets.safeDrawing.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal)
    ) { innerPadding ->
        AuroraBackground {
        Column(
            modifier = Modifier
                .padding(innerPadding)
                // Chain scroll connections - bottom bar tracking first, then topbar behavior
                .let { modifier ->
                    if (bottomBarScrollConnection != null) {
                        modifier
                            .nestedScroll(bottomBarScrollConnection)
                            .nestedScroll(scrollBehavior.nestedScrollConnection)
                    } else {
                        modifier.nestedScroll(scrollBehavior.nestedScrollConnection)
                    }
                }
                .verticalScroll(rememberScrollState())
                .padding(top = 16.dp)
                .padding(bottom = navBarPadding)
                .padding(horizontal = 16.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            StatusCard(
                kernelVersionParam = kernelVersion,
                ksuVersionParam = ksuVersion,
                uapiVerParam = kernelUAPIVersion,
                lkmModeParam = lkmMode,
                safeModeParam = safeMode,
                lateLoadModeParam = lateLoadMode,
                suCompatDisabledParam = suCompatDisabled,
                managerAuthorizedParam = isManager,
                ksuVersionTagParam = ksuVersionTag,
                showJailbreakAction = jailbreakSupported,
                jailbreakLaunching = jailbreakLaunching,
                onClickJailbreak = {
                    if (!jailbreakLaunching) {
                        jailbreakLaunching = JailbreakMode.start(context)
                        if (jailbreakLaunching) {
                            Toast.makeText(context, R.string.home_jailbreak_starting, Toast.LENGTH_LONG).show()
                            jailbreakScope.launch {
                                delay(30_000)
                                if (jailbreakLaunching) {
                                    jailbreakLaunching = false
                                    Toast.makeText(context, R.string.jailbreak_timeout, Toast.LENGTH_LONG).show()
                                }
                            }
                        } else {
                            Toast.makeText(context, R.string.home_jailbreak_unavailable, Toast.LENGTH_LONG).show()
                        }
                    }
                },
                onClickInstall = { navigator.navigate(InstallScreenDestination) }
            )

            if (!rootPresent) {
                NonRootedWelcomeCard(
                    onOpenBlRoot = { navigator.navigate(GhostlockScreenDestination) }
                )
            }

            if (fullFeatured) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(IntrinsicSize.Min),
                    horizontalArrangement = Arrangement.spacedBy(14.dp)
                ) {
                    Box(modifier = Modifier.weight(1f)) {
                        SuperuserCard(
                            onClick = {
                                navigator.navigate(SuperUserScreenDestination) {
                                    popUpTo(NavGraphs.root.startRoute) {
                                        saveState = true
                                    }
                                    launchSingleTop = true
                                    restoreState = true
                                }
                            }
                        )
                    }

                    Box(modifier = Modifier.weight(1f)) {
                        ModuleCard(
                            onClick = {
                                navigator.navigate(ModuleScreenDestination) {
                                    popUpTo(NavGraphs.root.startRoute) {
                                        saveState = true
                                    }
                                    launchSingleTop = true
                                    restoreState = true
                                }
                            }
                        )
                    }
                }
            }

            if (isManager && requiresNewKernel) {
                if (uapiMismatch) {
                    WarningCard(
                        stringResource(
                            id = R.string.uapi_mismatch,
                            managerUAPIVersion,
                            kernelUAPIVersion ?: 0,
                        )
                    )
                }

                val currentVersionCode = getManagerVersion(context).second
                if (ksuVersion != null && currentVersionCode < ksuVersion.toLong()) {
                    WarningCard(
                        stringResource(
                            id = R.string.require_manager_version,
                            currentVersionCode,
                            ksuVersion
                        )
                    )
                } else if (ksuVersion != null && ksuVersion < Natives.MINIMAL_SUPPORTED_KERNEL) {
                    WarningCard(
                        stringResource(
                            id = R.string.require_kernel_version,
                            ksuVersion,
                            Natives.MINIMAL_SUPPORTED_KERNEL
                        )
                    )
                }
            }

            if (ksuVersion != null && !rootPresent) {
                WarningCard(
                    stringResource(id = R.string.grant_root_failed),
                    onClick = {
                        restartActivity(context)
                    }
                )
            }

            val checkUpdate = remember { prefs.getBoolean("check_update", true) }
            if (checkUpdate) {
                UpdateCard()
            }

            InfoCard(
                autoExpand = developerOptionsEnabled,
                detectedKernelVersion = detectedKernelVersion
            )
            ContributorsCard()
            Spacer(Modifier)
        }
        }
    }
}

@Composable
private fun NonRootedWelcomeCard(onOpenBlRoot: () -> Unit) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(28.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.primaryContainer
        )
    ) {
        Column(
            modifier = Modifier.padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(48.dp)
                        .clip(CircleShape)
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Filled.Security,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary
                    )
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = stringResource(R.string.home_non_rooted_title),
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Bold,
                        color = MaterialTheme.colorScheme.onPrimaryContainer
                    )
                    Text(
                        text = stringResource(R.string.home_non_rooted_status),
                        style = MaterialTheme.typography.labelLarge,
                        color = MaterialTheme.colorScheme.onPrimaryContainer.copy(alpha = 0.72f)
                    )
                }
            }
            Text(
                text = stringResource(R.string.home_non_rooted_message),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onPrimaryContainer
            )
            Button(
                onClick = onOpenBlRoot,
                modifier = Modifier.fillMaxWidth(),
                colors = ButtonDefaults.buttonColors(
                    containerColor = MaterialTheme.colorScheme.primary,
                    contentColor = MaterialTheme.colorScheme.onPrimary
                )
            ) {
                Icon(Icons.Filled.Security, contentDescription = null)
                Spacer(Modifier.width(8.dp))
                Text(stringResource(R.string.home_open_bl_root))
            }
        }
    }
}

@Composable
private fun SuperuserCard(onClick: (() -> Unit)? = null) {
    val count = getSuperuserCount()
    Card(
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = 0.94f)
        ),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)),
        modifier = Modifier
            .height(IntrinsicSize.Min)
            .then(if (onClick != null) Modifier.clickable { onClick() } else Modifier)
    ) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(42.dp)
                    .clip(RoundedCornerShape(14.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Filled.Security,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp)
                )
            }
            Column(
                verticalArrangement = Arrangement.spacedBy(2.dp)
            ) {
                Text(
                    text = if (count <= 1) {
                        stringResource(R.string.home_superuser_count_singular)
                    } else {
                        stringResource(R.string.home_superuser_count_plural)
                    },
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Text(
                    text = count.toString(),
                    style = MaterialTheme.typography.titleLarge,
                    fontWeight = FontWeight.Bold,
                    color = MaterialTheme.colorScheme.onSurface
                )
            }
        }
    }
}

@Composable
private fun ModuleCard(onClick: (() -> Unit)? = null) {
    val count = getModuleCount()
    val moduleViewModel: ModuleViewModel = viewModel()

    val moduleUpdateCount = moduleViewModel.moduleUpdateCount

    // State machine: 0 = nothing, 1 = show "+ Update!", 2 = show "+ X"
    var step by remember { mutableStateOf(0) }

    LaunchedEffect(moduleUpdateCount) {
        if (moduleUpdateCount > 0) {
            step = 1
            delay(1200) // show "+ Update!" for a moment
            step = 2
        } else {
            step = 0
        }
    }

    Card(
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = 0.94f)
        ),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)),
        modifier = Modifier
            .height(IntrinsicSize.Min)
            .then(if (onClick != null) Modifier.clickable { onClick() } else Modifier)
    ) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(42.dp)
                    .clip(RoundedCornerShape(14.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Filled.Extension,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp)
                )
            }
            Column(
                verticalArrangement = Arrangement.spacedBy(2.dp)
            ) {
                Text(
                    text = if (count <= 1) {
                        stringResource(R.string.home_module_count_singular)
                    } else {
                        stringResource(R.string.home_module_count_plural)
                    },
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )

                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        text = count.toString(),
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Bold,
                        color = MaterialTheme.colorScheme.onSurface
                    )

                    if (moduleUpdateCount > 0) {
                        Spacer(Modifier.width(6.dp))

                        Row(verticalAlignment = Alignment.CenterVertically) {
                            // Keep the "|" static
                            Text(
                                text = "|",
                                style = MaterialTheme.typography.titleMedium,
                                fontWeight = FontWeight.SemiBold,
                                color = MaterialTheme.colorScheme.outline
                            )

                            Spacer(Modifier.width(4.dp))

                            // Animate only the right-side text
                            AnimatedContent(
                                targetState = step,
                                transitionSpec = {
                                    slideInHorizontally { -it } + fadeIn() togetherWith
                                            slideOutHorizontally { it } + fadeOut()
                                }
                            ) { target ->
                                when (target) {
                                    1 -> Text(
                                        text = stringResource(id = R.string.home_module_update_available),
                                        style = MaterialTheme.typography.labelMedium,
                                        fontWeight = FontWeight.Bold,
                                        color = MaterialTheme.colorScheme.primary
                                    )
                                    2 -> Text(
                                        text = buildAnnotatedString {
                                            append(moduleUpdateCount.toString())
                                            append("*")
                                        },
                                        style = MaterialTheme.typography.labelMedium,
                                        fontWeight = FontWeight.Bold,
                                        color = MaterialTheme.colorScheme.primary
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
fun UpdateCard() {
    val context = LocalContext.current
    val latestVersionInfo = LatestVersionInfo()
    
    var preferSpoofed by remember { mutableStateOf(false) }
    var updateDownloadId by remember { mutableStateOf<Long?>(null) }
    val updateScope = rememberCoroutineScope()

    DownloadListener(
        context = context,
        downloadId = updateDownloadId,
        onDownloaded = { uri ->
            updateScope.launch(Dispatchers.IO) {
                val installed = installDownloadedApk(context, uri)
                withContext(Dispatchers.Main) {
                    updateDownloadId = null
                    Toast.makeText(
                        context,
                        if (installed) "ZSU update installed" else "ZSU update install failed",
                        Toast.LENGTH_LONG
                    ).show()
                }
            }
        },
        onFailed = {
            updateDownloadId = null
            Toast.makeText(context, "ZSU update download failed", Toast.LENGTH_LONG).show()
        }
    )
    
    val newVersion by produceState(initialValue = latestVersionInfo, key1 = preferSpoofed) {
        value = withContext(Dispatchers.IO) {
            checkNewVersion(preferSpoofed)
        }
    }

    val currentVersionCode = getManagerVersion(context).second
    val newVersionCode = newVersion.versionCode
    val newVersionUrl = newVersion.downloadUrl
    val changelog = newVersion.changelog
    val newVersionTag = newVersion.versionTag

    val zsuLinkContext = LocalContext.current
    val title = stringResource(id = R.string.module_changelog)
    val updateText = stringResource(id = R.string.module_update)

    AnimatedVisibility(
        visible = newVersionCode > currentVersionCode,
        enter = fadeIn() + expandVertically(),
        exit = shrinkVertically() + fadeOut()
    ) {
        val updateDialog = rememberConfirmDialog(onConfirm = {
            updateScope.launch {
                try {
                    val fileName = "ZSU-update-${newVersion.versionCode}.apk"
                    val id = withContext(Dispatchers.IO) {
                        download(
                            context = context,
                            url = newVersionUrl,
                            fileName = fileName,
                            description = "Downloading ZSU update",
                            onDownloading = {
                                Toast.makeText(context, "Downloading ZSU update…", Toast.LENGTH_SHORT).show()
                            },
                            onFailed = {
                                Toast.makeText(context, "ZSU update download failed", Toast.LENGTH_LONG).show()
                            }
                        )
                    }
                    updateDownloadId = id
                } catch (e: Exception) {
                    Toast.makeText(
                        context,
                        "ZSU update download failed: ${e.message}",
                        Toast.LENGTH_LONG
                    ).show()
                }
            }
        })
        Card(
            modifier = Modifier.clickable {
                    if (changelog.isEmpty()) {
                        updateScope.launch {
                            try {
                                val id = withContext(Dispatchers.IO) {
                                    download(
                                        context = context,
                                        url = newVersionUrl,
                                        fileName = "ZSU-update-${newVersion.versionCode}.apk",
                                        description = "Downloading ZSU update",
                                        onDownloading = {
                                            Toast.makeText(context, "Downloading ZSU update…", Toast.LENGTH_SHORT).show()
                                        },
                                        onFailed = {
                                            Toast.makeText(context, "ZSU update download failed", Toast.LENGTH_LONG).show()
                                        }
                                    )
                                }
                                updateDownloadId = id
                            } catch (e: Exception) {
                                Toast.makeText(context, "ZSU update download failed: ${e.message}", Toast.LENGTH_LONG).show()
                            }
                        }
                    } else {
                    updateDialog.showConfirm(
                        title = title,
                        content = changelog,
                        markdown = true,
                        confirm = updateText
                    )
                }
            },
            shape = RoundedCornerShape(24.dp),
            colors = CardDefaults.cardColors(
                containerColor = MaterialTheme.colorScheme.surfaceContainerHigh
            ),
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.48f))
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(24.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Icon(
                        imageVector = Icons.Filled.Update,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.padding(end = 20.dp)
                    )
                    Text(
                        text = if (!newVersionTag.isNullOrEmpty()) {
                            stringResource(id = R.string.new_version_available, newVersionTag, newVersionCode)
                        } else {
                            stringResource(id = R.string.new_version_available, "", newVersionCode)
                        },
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Spacer(modifier = Modifier.weight(1f))
                    Icon(
                        imageVector = Icons.AutoMirrored.Filled.ArrowForward,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary
                    )
                }
                
                Spacer(modifier = Modifier.height(20.dp))
                
                Column(modifier = Modifier.fillMaxWidth()) {
                    Text(
                        text = stringResource(id = R.string.select_build_type),
                        style = MaterialTheme.typography.labelMedium,
                        modifier = Modifier.padding(bottom = 12.dp)
                    )
                    
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(48.dp)
                            .background(
                                color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.12f),
                                shape = RoundedCornerShape(12.dp)
                            )
                            .padding(4.dp),
                        horizontalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        if (!preferSpoofed) {
                            FilledTonalButton(
                                onClick = { preferSpoofed = false },
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxHeight(),
                                colors = ButtonDefaults.filledTonalButtonColors(
                                    containerColor = MaterialTheme.colorScheme.primaryContainer,
                                    contentColor = MaterialTheme.colorScheme.onPrimaryContainer
                                ),
                                shape = RoundedCornerShape(10.dp)
                            ) {
                                Row(
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Icon(
                                        imageVector = Icons.Filled.Verified,
                                        contentDescription = null,
                                        modifier = Modifier.size(18.dp)
                                    )
                                    Text(stringResource(id = R.string.main), style = MaterialTheme.typography.labelMedium)
                                }
                            }
                        } else {
                            FilledTonalButton(
                                onClick = { preferSpoofed = false },
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxHeight(),
                                colors = ButtonDefaults.filledTonalButtonColors(
                                    containerColor = MaterialTheme.colorScheme.secondaryContainer.copy(alpha = 0.69f),
                                    contentColor = MaterialTheme.colorScheme.onSecondaryContainer
                                ),
                                shape = RoundedCornerShape(10.dp)
                            ) {
                                Row(
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Icon(
                                        imageVector = Icons.Filled.Verified,
                                        contentDescription = null,
                                        modifier = Modifier.size(18.dp)
                                    )
                                    Text(stringResource(id = R.string.main), style = MaterialTheme.typography.labelMedium)
                                }
                            }
                        }
                        
                        if (preferSpoofed) {
                            FilledTonalButton(
                                onClick = { preferSpoofed = true },
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxHeight(),
                                colors = ButtonDefaults.filledTonalButtonColors(
                                    containerColor = MaterialTheme.colorScheme.primaryContainer,
                                    contentColor = MaterialTheme.colorScheme.onPrimaryContainer
                                ),
                                shape = RoundedCornerShape(10.dp)
                            ) {
                                Row(
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Icon(
                                        imageVector = Icons.Filled.VisibilityOff,
                                        contentDescription = null,
                                        modifier = Modifier.size(18.dp)
                                    )
                                    Text(stringResource(id = R.string.spoofed), style = MaterialTheme.typography.labelMedium)
                                }
                            }
                        } else {
                            FilledTonalButton(
                                onClick = { preferSpoofed = true },
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxHeight(),
                                colors = ButtonDefaults.filledTonalButtonColors(
                                    containerColor = MaterialTheme.colorScheme.secondaryContainer.copy(alpha = 0.69f),
                                    contentColor = MaterialTheme.colorScheme.onSecondaryContainer
                                ),
                                shape = RoundedCornerShape(10.dp)
                            ) {
                                Row(
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Icon(
                                        imageVector = Icons.Filled.VisibilityOff,
                                        contentDescription = null,
                                        modifier = Modifier.size(18.dp)
                                    )
                                    Text(stringResource(id = R.string.spoofed), style = MaterialTheme.typography.labelMedium)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
fun RebootDropdownItem(@StringRes id: Int, reason: String = "") {
    DropdownMenuItem(text = {
        Text(stringResource(id))
    }, onClick = {
        reboot(reason)
    })
}

// @Composable
// fun getSeasonalIcon(): ImageVector {
//     val month = Calendar.getInstance().get(Calendar.MONTH) // 0-11 for January-December
//     return when (month) {
//         Calendar.DECEMBER, Calendar.JANUARY, Calendar.FEBRUARY -> Icons.Filled.AcUnit // Winter
//         Calendar.MARCH, Calendar.APRIL, Calendar.MAY -> Icons.Filled.Spa // Spring
//         Calendar.JUNE, Calendar.JULY, Calendar.AUGUST -> Icons.Filled.WbSunny // Summer
//         Calendar.SEPTEMBER, Calendar.OCTOBER, Calendar.NOVEMBER -> Icons.Filled.Forest // Fall
//         else -> Icons.Filled.Whatshot // Fallback icon
//     }
// }


@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TopBar(
    kernelVersion: KernelVersion,
    ksuVersion: Int?,
    onInstallClick: () -> Unit,
    scrollBehavior: TopAppBarScrollBehavior? = null
) {
    var isSpinning by remember { mutableStateOf(false) }
    var rotationTarget by remember { mutableStateOf(0f) }
    val rotation by animateFloatAsState(
        targetValue = rotationTarget,
        animationSpec = tween(
            durationMillis = 1400,
            easing = androidx.compose.animation.core.FastOutSlowInEasing
        ),
        finishedListener = {
            isSpinning = false
        }
    )

    val moduleViewModel: ModuleViewModel = viewModel()
    
    val webUILauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.StartActivityForResult()
    ) { }

    val context = LocalContext.current

    LaunchedEffect(Unit) {
        isSpinning = true
        rotationTarget += 360f * 6
    }

        TopAppBar(
        title = {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.clickable(
                    indication = null,
                    interactionSource = remember { MutableInteractionSource() }
                ) {
                    if (!isSpinning) {
                        isSpinning = true
                        rotationTarget += 360f * 6
                    }
                }
            ) {
                Box(
                    modifier = Modifier
                        .padding(end = 10.dp)
                        .size(44.dp)
                        .clip(CircleShape)
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                    contentAlignment = Alignment.Center
                ) {
                    Image(
                        painter = painterResource(R.drawable.ic_zsu),
                        contentDescription = null,
                        modifier = Modifier
                            .size(38.dp)
                            .clip(CircleShape)
                            .graphicsLayer {
                                rotationZ = rotation
                            }
                    )
                }
                Column {
                    Text(
                        text = stringResource(R.string.app_name),
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Black,
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Text(
                        text = "ZSU • KERNEL MANAGER",
                        style = MaterialTheme.typography.labelSmall,
                        fontWeight = FontWeight.SemiBold,
                        color = MaterialTheme.colorScheme.primary,
                        letterSpacing = 1.1.sp
                    )
                }
            }
        },
        actions = {
            if (ksuVersion != null) {
                IconButton(onClick = onInstallClick) {
                    Icon(
                        imageVector = Icons.Filled.Archive,
                        contentDescription = stringResource(id = R.string.install)
                    )
                }
            }

            if (ksuVersion != null) {
                var showDropdown by remember { mutableStateOf(false) }
                IconButton(onClick = {
                    showDropdown = true
                }) {
                    Icon(
                        imageVector = Icons.Filled.PowerSettingsNew,
                        contentDescription = stringResource(id = R.string.reboot)
                    )

                    DropdownMenu(expanded = showDropdown, onDismissRequest = {
                        showDropdown = false
                    }) {
                        RebootDropdownItem(id = R.string.reboot, reason = "normal")
                        RebootDropdownItem(id = R.string.reboot_userspace, reason = "soft-reboot")

                        val pm =
                            LocalContext.current.getSystemService(Context.POWER_SERVICE) as PowerManager?
                        @Suppress("DEPRECATION")
                        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && pm?.isRebootingUserspaceSupported == true) {
                            RebootDropdownItem(id = R.string.reboot_userspace, reason = "userspace")
                        }
                        RebootDropdownItem(id = R.string.reboot_recovery, reason = "recovery")
                        RebootDropdownItem(id = R.string.reboot_bootloader, reason = "bootloader")
                        RebootDropdownItem(id = R.string.reboot_download, reason = "download")
                        RebootDropdownItem(id = R.string.reboot_edl, reason = "edl")
                    }
                }
            }
        },
        windowInsets = WindowInsets.safeDrawing.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal),
        scrollBehavior = scrollBehavior,
        colors = TopAppBarDefaults.topAppBarColors(
            containerColor = Color.Transparent,
            scrolledContainerColor = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = 0.94f),
        )
    )
}


@Composable
private fun StatusCard(
    kernelVersionParam: KernelVersion,
    ksuVersionParam: Int?,
    uapiVerParam: Int? = null,
    lkmModeParam: Boolean?,
    safeModeParam: Boolean = false,
    lateLoadModeParam: Boolean = false,
    suCompatDisabledParam: Boolean = false,
    moduleUpdateCount: Int = 0,
    managerAuthorizedParam: Boolean = true,
    ksuVersionTagParam: String? = null,
    showJailbreakAction: Boolean = false,
    jailbreakLaunching: Boolean = false,
    onClickJailbreak: () -> Unit = {},
    onClickInstall: () -> Unit = {}
) {
    val context = LocalContext.current
    val statusAccent = when {
        ksuVersionParam != null && managerAuthorizedParam -> MaterialTheme.colorScheme.primary
        ksuVersionParam != null || kernelVersionParam.isGKI() -> MaterialTheme.colorScheme.secondary
        else -> MaterialTheme.colorScheme.error
    }
    val statusSurface = when {
        ksuVersionParam != null && managerAuthorizedParam -> MaterialTheme.colorScheme.surfaceContainerHigh
        ksuVersionParam != null || kernelVersionParam.isGKI() -> MaterialTheme.colorScheme.surfaceContainer
        else -> MaterialTheme.colorScheme.errorContainer.copy(alpha = 0.42f)
    }

    Card(
        shape = RoundedCornerShape(28.dp),
        colors = CardDefaults.cardColors(containerColor = statusSurface),
        border = BorderStroke(1.dp, statusAccent.copy(alpha = 0.55f))
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .background(
                    Brush.linearGradient(
                        listOf(
                            statusAccent.copy(alpha = 0.20f),
                            statusAccent.copy(alpha = 0.04f),
                            Color.Transparent
                        )
                    )
                )
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable {
                        if (ksuVersionParam == null) {
                            onClickInstall()
                        }
                    }
                    .padding(22.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                when {
                    ksuVersionParam != null && managerAuthorizedParam -> {
                        val workingMode = if (lkmModeParam == true || lkmModeParam == false) {
                            val mode = if (lkmModeParam == true) "LKM" else "BUILT-IN"
                            "$mode (" + kernelVersionParam.getKernelType() + ")"
                        } else kernelVersionParam.getKernelType()

                        Box(
                            modifier = Modifier
                                .size(48.dp)
                                .clip(RoundedCornerShape(16.dp))
                                .background(statusAccent.copy(alpha = 0.16f)),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                imageVector = Icons.Filled.Mood,
                                contentDescription = null,
                                tint = statusAccent
                            )
                        }
                        Column(
                            modifier = Modifier.padding(start = 16.dp),
                            verticalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            val labelStyle = LabelItemDefaults.style
                            TextRow(
                                trailingContent = {
                                    Row(
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                                    ) {
                                        LabelItem(
                                            icon = if (safeModeParam) {

                                                {
                                                    Icon(
                                                        imageVector = Icons.Filled.Security,
                                                        tint = MaterialTheme.colorScheme.onSecondaryContainer,
                                                        contentDescription = null
                                                    )
                                                }
                                            } else {
                                                {
                                                    Icon(
                                                        imageVector = Icons.Filled.VerifiedUser,
                                                        tint = MaterialTheme.colorScheme.onSecondaryContainer,
                                                        contentDescription = null
                                                    )
                                                }
                                            },
                                            text = {
                                                Text(
                                                    text = workingMode,
                                                    style = labelStyle.textStyle.copy(
                                                        color = MaterialTheme.colorScheme.onSecondaryContainer,
                                                    )
                                                )
                                            },
                                            style = LabelItemDefaults.style.copy(
                                                containerColor = MaterialTheme.colorScheme.secondaryContainer
                                            )
                                        )
                                        if (suCompatDisabledParam) {
                                            LabelItem(
                                                icon = {
                                                    Icon(
                                                        imageVector = Icons.Filled.Warning,
                                                        tint = MaterialTheme.colorScheme.onTertiaryContainer,
                                                        contentDescription = null
                                                    )
                                                },
                                                text = {
                                                    Text(
                                                        text = stringResource(R.string.sucompat_disabled),
                                                        style = labelStyle.textStyle.copy(
                                                            color = MaterialTheme.colorScheme.onTertiaryContainer,
                                                        )
                                                    )
                                                },
                                                style = LabelItemDefaults.style.copy(
                                                    containerColor = MaterialTheme.colorScheme.tertiaryContainer
                                                )
                                            )
                                        }
                                        if (lateLoadModeParam) {
                                            LabelItem(
                                                icon = {
                                                    Icon(
                                                        imageVector = Icons.Filled.Warning,
                                                        tint = MaterialTheme.colorScheme.onSurfaceVariant,
                                                        contentDescription = null
                                                    )
                                                },
                                                text = {
                                                    Text(
                                                        text = stringResource(R.string.jailbreak_mode),
                                                        style = labelStyle.textStyle.copy(
                                                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                                                        )
                                                    )
                                                },
                                                style = LabelItemDefaults.style.copy(
                                                    containerColor = MaterialTheme.colorScheme.surfaceVariant
                                                )
                                            )
                                        }
                                    }
                                }
                            ) {
                                Text(
                                    text = stringResource(id = R.string.home_working),
                                    style = MaterialTheme.typography.titleMedium,
                                    fontWeight = FontWeight.SemiBold
                                )
                            }

                            val ksuVer = ksuVersionParam ?: 0
                            val uapiVer = uapiVerParam ?: 0
                            val tag = if (!ksuVersionTagParam.isNullOrEmpty()) ksuVersionTagParam else "v0.0.0"
                            val versionText = stringResource(
                                R.string.home_working_version,
                                tag,
                                "$ksuVer-$uapiVer"
                            )
                            Text(
                                text = versionText,
                                style = MaterialTheme.typography.bodySmall
                            )
                        }
                    }

                    ksuVersionParam != null -> {
                        Icon(Icons.Filled.Warning, null)
                        Column(Modifier.padding(start = 20.dp)) {
                            Text(
                                text = stringResource(R.string.home_kernel_detected_manager_unrecognized),
                                style = MaterialTheme.typography.titleMedium
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = stringResource(
                                    R.string.home_kernel_detected_manager_unrecognized_tip,
                                    ksuVersionParam
                                ),
                                style = MaterialTheme.typography.bodyMedium
                            )
                        }
                    }

                    kernelVersionParam.isGKI() -> {
                        Icon(Icons.Filled.AutoFixHigh, null)
                        Column(Modifier.padding(start = 20.dp)) {
                            Text(
                                text = stringResource(R.string.home_not_installed),
                                style = MaterialTheme.typography.titleMedium
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = stringResource(R.string.home_click_to_install),
                                style = MaterialTheme.typography.bodyMedium
                            )
                            if (showJailbreakAction) {
                                Spacer(Modifier.height(12.dp))
                                Button(
                                    onClick = onClickJailbreak,
                                    enabled = !jailbreakLaunching,
                                    colors = ButtonDefaults.buttonColors(
                                        containerColor = MaterialTheme.colorScheme.surfaceVariant,
                                        contentColor = MaterialTheme.colorScheme.onSurfaceVariant,
                                        disabledContainerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f),
                                        disabledContentColor = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.55f)
                                    )
                                ) {
                                    Icon(Icons.Filled.Bolt, contentDescription = null)
                                    Spacer(Modifier.width(8.dp))
                                    Text(
                                        stringResource(
                                            if (jailbreakLaunching) R.string.home_jailbreak_starting
                                            else R.string.home_jailbreak
                                        )
                                    )
                                }
                            }
                        }
                    }

                    else -> {
                        Icon(Icons.Filled.MoodBad, null)
                        Column(Modifier.padding(start = 20.dp)) {
                            Text(
                                text = stringResource(R.string.home_failure),
                                style = MaterialTheme.typography.titleMedium
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = stringResource(R.string.home_failure_tip),
                                style = MaterialTheme.typography.bodyMedium
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
fun WarningCard(
    message: String, color: Color = MaterialTheme.colorScheme.error, onClick: (() -> Unit)? = null
) {
    ElevatedCard(
        shape = RoundedCornerShape(22.dp),
        colors = CardDefaults.elevatedCardColors(
            containerColor = MaterialTheme.colorScheme.surfaceContainerHigh,
            contentColor = MaterialTheme.colorScheme.onSurface
        )
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .then(onClick?.let { Modifier.clickable { it() } } ?: Modifier)
                .padding(20.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .padding(end = 16.dp)
                    .size(40.dp)
                    .clip(RoundedCornerShape(13.dp))
                    .background(color.copy(alpha = 0.16f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Filled.SentimentDissatisfied,
                    contentDescription = null,
                    tint = color
                )
            }
            Text(
                text = message, style = MaterialTheme.typography.bodyMedium
            )
        }
    }
}

@Composable
private fun InfoCard(
    autoExpand: Boolean = false,
    detectedKernelVersion: Int? = null
) {
    val context = LocalContext.current

    val prefs = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    val ksuVersion = detectedKernelVersion

    var expanded by rememberSaveable { mutableStateOf(false) }

    val developerOptionsEnabled = prefs.getBoolean("enable_developer_options", false)

    LaunchedEffect(autoExpand) {
        if (autoExpand) {
            expanded = true
        }
    }   

    Card(
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = 0.94f)
        ),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.65f))
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = 22.dp, top = 22.dp, end = 22.dp, bottom = 18.dp)
        ) {
            @Composable
            fun InfoCardItem(label: String, content: String, icon: Any? = null) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    if (icon != null) {
                        when (icon) {
                            is ImageVector -> Icon(
                                imageVector = icon,
                                contentDescription = null,
                                modifier = Modifier.padding(end = 20.dp)
                            )
                            is Painter -> Icon(
                                painter = icon,
                                contentDescription = null,
                                modifier = Modifier.padding(end = 20.dp)
                            )
                        }
                    }
                    Column {
                        Text(
                            text = label,
                            style = MaterialTheme.typography.titleMedium,
                            fontWeight = FontWeight.SemiBold
                        )
                        Text(
                            text = content,
                            style = MaterialTheme.typography.bodySmall,
                            modifier = Modifier.padding(top = 4.dp)
                        )
                    }
                }
            }

            Column {
                val managerVersion = getManagerVersion(context)
                val managerUAPIVersion = Natives.managerUAPIVersion
                InfoCardItem(
                    label = stringResource(R.string.home_manager_version),
                    content = if (
                        developerOptionsEnabled
                    ) {
                        "${managerVersion.first} (${managerVersion.second}-${managerUAPIVersion}) | UID: ${Natives.getManagerAppid()}"
                    } else {
                        "${managerVersion.first} (${managerVersion.second}-${managerUAPIVersion})"
                    },
                    icon = Icons.Filled.AutoAwesomeMotion,
                )

                if (ksuVersion != null) {

                    val hookMode =
                        Natives.getHookMode()
                            .takeUnless { it.isNullOrBlank() }
                            ?: stringResource(R.string.unavailable)

                    Spacer(Modifier.height(16.dp))

                    InfoCardItem(
                        label   = stringResource(R.string.hook_mode),
                        content = hookMode,
                        icon    = Icons.Filled.Phishing,
                    )
                }

                if (ksuVersion != null) {
                    val metaModule = getMetaModule()
                    val moduleViewModel: ModuleViewModel = viewModel()
                    val metaInfo = moduleViewModel.moduleList.firstOrNull { it.isMetaModule }
                    val metaDetail = if (metaInfo != null) " | ${metaInfo.name} | ${metaInfo.version}" else ""
                    Spacer(Modifier.height(16.dp))
                    InfoCardItem(
                        label = stringResource(R.string.home_metamodule_status),
                        content = when {
                            metaModule == "Installed" && metaInfo != null && !metaInfo.enabled ->
                                stringResource(R.string.disabled) + metaDetail
                            metaModule == "Installed" ->
                                stringResource(R.string.installed) + metaDetail
                            else ->
                                stringResource(R.string.home_not_installed)
                        },
                        icon = Icons.Filled.SettingsSuggest
                    )

                    val suSFS = getSuSFS()
                    if (suSFS == "Supported") {
                        Spacer(Modifier.height(16.dp))
                        InfoCardItem(
                            label = stringResource(R.string.home_susfs_version),
                            content = "${stringResource(R.string.supported)} | ${getSuSFSVersion()} (${getSuSFSVariant()})",
                            icon = painterResource(R.drawable.ic_sus),
                        )
                    }

                    if (Natives.isZygiskEnabled()) {
                        Spacer(Modifier.height(16.dp))
                        val zygiskInfo = moduleViewModel.moduleList.firstOrNull { it.isZygisk && it.enabled }
                        val zygiskDetail = if (zygiskInfo != null) " | ${zygiskInfo.name} | ${zygiskInfo.version}" else ""
                        InfoCardItem(
                            label = stringResource(R.string.zygisk_status),
                            content = stringResource(R.string.enabled) + zygiskDetail,
                            icon = Icons.Filled.Vaccines
                        )
                    }
                }

                AnimatedVisibility(visible = expanded) {
                    val uname = Os.uname()
                    Column {
                        Spacer(Modifier.height(16.dp))
                        InfoCardItem(
                            label = stringResource(R.string.home_kernel),
                            content = "${uname.release} (${uname.machine})",
                            icon = painterResource(R.drawable.ic_linux),
                        )

                        Spacer(Modifier.height(16.dp))
                        InfoCardItem(
                            label = stringResource(R.string.home_android),
                            content = "${Build.VERSION.RELEASE} (${Build.VERSION.SDK_INT})",
                            icon = Icons.Filled.Android,
                        )

                        Spacer(Modifier.height(16.dp))
                        InfoCardItem(
                            label = stringResource(R.string.home_abi),
                            content = Build.SUPPORTED_ABIS.joinToString(", "),
                            icon = Icons.Filled.Memory,
                        )

                        Spacer(Modifier.height(16.dp))
                        InfoCardItem(
                            label = stringResource(R.string.home_selinux_status),
                            content = getSELinuxStatus(),
                            icon = Icons.Filled.Security,
                        )

                        
                        val statusInt = kotlin.runCatching {
                            Os.prctl(21, 0, 0, 0, 0)
                        }.getOrDefault(-1)

                        val seccompStatus = when (statusInt) {
                            -1 -> stringResource(R.string.seccomp_status_not_supported)
                            0 -> stringResource(R.string.seccomp_status_disabled)
                            1 -> stringResource(R.string.seccomp_status_strict)
                            2 -> stringResource(R.string.seccomp_status_filter)
                            else -> stringResource(R.string.seccomp_status_unknown)
                        }

                        Spacer(Modifier.height(16.dp))
                        InfoCardItem(
                            label = stringResource(R.string.home_seccomp_status),
                            content = seccompStatus,
                            icon = Icons.Filled.LocalPolice
                        )
                    }
                }

                Spacer(Modifier.height(16.dp))
                Row(
                    modifier = Modifier
                        .fillMaxWidth(),
                    horizontalArrangement = Arrangement.Center
                ) {
                    val rotationAngle by animateFloatAsState(
                        targetValue = if (expanded) 180f else 0f,
                        animationSpec = tween(durationMillis = 300)
                    )
                    
                    IconButton(
                        onClick = { expanded = !expanded },
                        modifier = Modifier.size(36.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Filled.KeyboardArrowDown,
                            contentDescription = if (expanded) "Show less" else "Show more",
                            modifier = Modifier.graphicsLayer {
                                rotationZ = rotationAngle
                            }
                        )
                    }
                }
            }
        }
    }
}

data class Contributor(
    val login: String,
    val name: String? = null,
    val accountUrl: String,
    val role: String,
    val channelUrl: String,
    val avatarRes: Int? = null,
    val discordUrl: String? = null,
    val channelLabel: String = "Channel"
)

@Composable
fun ContributorsCard() {
    val zsuLinkContext = LocalContext.current

    val contributors = listOf(
        Contributor(
            login = "Only7rb-coder",
            name = "MARO_ROOT",
            accountUrl = "https://t.me/maro_root",
            role = "ZSU Owner & Maintainer",
            channelUrl = "https://t.me/maroroot"
        ),
        Contributor(
            login = "CheatNinja",
            accountUrl = "https://t.me/ileadershipi",
            role = "ZSU Partner",
            channelUrl = "https://t.me/CheatNinja_TGs_Official",
            avatarRes = R.drawable.cheatninja_logo
        ),
        Contributor(
            login = "Insight VIP",
            accountUrl = "https://t.me/Vennom1533",
            role = "ZSU Partner",
            channelUrl = "https://t.me/Vennom1533",
            avatarRes = R.drawable.vennom_logo,
            discordUrl = "https://discord.gg/QfVMarPFD",
            channelLabel = "Owner"
        )
    )

    Card(
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(
            containerColor = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = 0.94f)
        ),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.65f))
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(22.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = stringResource(R.string.contributors).uppercase(),
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.Bold,
                color = MaterialTheme.colorScheme.primary,
                letterSpacing = 1.1.sp
            )

            contributors.forEachIndexed { index, contributor ->
                ContributorRow(
                    contributor = contributor,
                    onProfileClick = { safeOpenUri(zsuLinkContext, contributor.accountUrl) },
                    onDonateClick = { safeOpenUri(zsuLinkContext, contributor.channelUrl) },
                    onDiscordClick = contributor.discordUrl?.let { url ->
                        { safeOpenUri(zsuLinkContext, url) }
                    }
                )
                if (index != contributors.lastIndex) {
                    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))
                }
            }
        }
    }
}

@Composable
private fun ContributorRow(
    contributor: Contributor,
    onProfileClick: () -> Unit,
    onDonateClick: () -> Unit,
    onDiscordClick: (() -> Unit)? = null
) {
    var imageLoadFailed by remember { mutableStateOf(false) }

    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Avatar + name/role
        Row(
            modifier = Modifier
                .weight(1f)
                .clip(RoundedCornerShape(14.dp))
                .clickable { onProfileClick() }
                .padding(vertical = 4.dp, horizontal = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            // Avatar
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .clip(CircleShape)
                    .border(
                        width = 0.5.dp,
                        color = MaterialTheme.colorScheme.outlineVariant,
                        shape = CircleShape
                    ),
                contentAlignment = Alignment.Center
            ) {
                if (contributor.avatarRes != null) {
                    Image(
                        painter = painterResource(contributor.avatarRes),
                        contentDescription = contributor.login,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize()
                    )
                } else if (!imageLoadFailed) {
                    AsyncImage(
                        model = ImageRequest.Builder(LocalContext.current)
                            .data("https://avatars.githubusercontent.com/${contributor.login}?s=80")
                            .crossfade(true)
                            .build(),
                        contentDescription = contributor.login,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize(),
                        onError = { imageLoadFailed = true }
                    )
                } else {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .background(MaterialTheme.colorScheme.secondaryContainer),
                        contentAlignment = Alignment.Center
                    ) {
                        Icon(
                            imageVector = Icons.Filled.Person,
                            contentDescription = null,
                            modifier = Modifier.size(20.dp),
                            tint = MaterialTheme.colorScheme.onSecondaryContainer
                        )
                    }
                }
            }

            // Name + role
            Column {
                Text(
                    text = contributor.name?.takeIf { it.isNotBlank() }
                        ?.let { "${contributor.login} ($it)" }
                        ?: contributor.login,
                    style = MaterialTheme.typography.bodyMedium,
                    fontWeight = FontWeight.SemiBold
                )
                Text(
                    text = contributor.role,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }

        Row(
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            OutlinedButton(
                onClick = onDonateClick,
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 4.dp),
                modifier = Modifier.height(30.dp),
                shape = RoundedCornerShape(20.dp),
                border = BorderStroke(0.5.dp, MaterialTheme.colorScheme.outlineVariant)
            ) {
                Icon(
                    painter = painterResource(R.drawable.ic_telegram),
                    contentDescription = contributor.channelLabel,
                    modifier = Modifier.size(13.dp),
                    tint = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Spacer(Modifier.width(5.dp))
                Text(
                    text = contributor.channelLabel,
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            if (onDiscordClick != null) {
                OutlinedButton(
                    onClick = onDiscordClick,
                    contentPadding = PaddingValues(horizontal = 10.dp, vertical = 4.dp),
                    modifier = Modifier.height(30.dp),
                    shape = RoundedCornerShape(20.dp),
                    border = BorderStroke(0.5.dp, MaterialTheme.colorScheme.outlineVariant)
                ) {
                    Text(
                        text = "Discord",
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
        }
    }
}

@Composable
fun IssueReportCard() {
    val zsuLinkContext = LocalContext.current
    val githubIssueUrl = stringResource(R.string.issue_report_github_link)
    val telegramUrl = stringResource(R.string.issue_report_telegram_link)

    Card {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(24.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.Center
            ) {
                IconButton(onClick = { safeOpenUri(zsuLinkContext, githubIssueUrl) }) {
                    Icon(
                        painter = painterResource(R.drawable.ic_github),
                        contentDescription = stringResource(R.string.issue_report_github),
                    )
                }
                IconButton(onClick = { safeOpenUri(zsuLinkContext, telegramUrl) }) {
                    Icon(
                        painter = painterResource(R.drawable.ic_telegram),
                        contentDescription = stringResource(R.string.issue_report_telegram),
                    )
                }
            }
        }
    }
}

@SuppressLint("RestrictedApi")
fun handleDynamicShortcuts(context: Context, moduleConfigs: List <Pair<ModuleViewModel.ModuleInfo, Int>>) {
    ShortcutManagerCompat.removeAllDynamicShortcuts(context)

    moduleConfigs.forEach { (module, iconRes) ->
        val shortcut = ShortcutInfoCompat.Builder(context, module.id)
            .setShortLabel(module.name)
            .setLongLabel(module.name)
            .setIcon(IconCompat.createWithResource(context, iconRes))
            .setCategories(setOf(ShortcutInfo.SHORTCUT_CATEGORY_CONVERSATION))
            .setIntent(
                Intent(context, WebUIActivity::class.java).apply {
                    action = Intent.ACTION_VIEW
                    data = "kernelsu://webui/${module.id}".toUri()
                    putExtra("id", module.id)
                    putExtra("name", module.name)
                }
            )
            .build()

        ShortcutManagerCompat.pushDynamicShortcut(context, shortcut)
    }
}

fun getManagerVersion(context: Context): Pair<String, Long> {
    val packageInfo = runCatching {
        context.packageManager.getPackageInfo(context.packageName, 0)
    }.getOrNull()
    if (packageInfo == null) {
        return Pair("unknown", 0L)
    }
    val versionCode = PackageInfoCompat.getLongVersionCode(packageInfo)
    return Pair(packageInfo.versionName ?: "unknown", versionCode)
}

@Preview
@Composable
private fun StatusCardPreview() {
    Column {
        StatusCard(KernelVersion(5, 10, 101), 1, 1, null, managerAuthorizedParam = true)
        StatusCard(KernelVersion(5, 10, 101), 20000, 1, true, managerAuthorizedParam = true)
        StatusCard(KernelVersion(5, 10, 101), 20000, 1, true, managerAuthorizedParam = false)
        StatusCard(KernelVersion(5, 10, 101), null, null, true)
        StatusCard(KernelVersion(4, 10, 101), null, null, false)
    }
}

@Preview
@Composable
private fun WarningCardPreview() {
    Column {
        WarningCard(message = "Warning message")
        WarningCard(
            message = "Warning message",
            MaterialTheme.colorScheme.outlineVariant,
            onClick = {})
    }
}
