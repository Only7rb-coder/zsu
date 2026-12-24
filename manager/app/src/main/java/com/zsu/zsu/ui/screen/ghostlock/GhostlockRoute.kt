package com.zsu.zsu.ui.screen.ghostlock

import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.core.net.toUri
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.zsu.zsu.R
import com.zsu.zsu.ghostlock.data.AndroidLSPrivilegeRepository
import com.zsu.zsu.ghostlock.ui.DocumentRequest
import com.zsu.zsu.ghostlock.ui.LSPrivilegeActions
import com.zsu.zsu.ghostlock.ui.LSPrivilegeEffect
import com.zsu.zsu.ghostlock.ui.LSPrivilegeUiState
import com.zsu.zsu.ghostlock.ui.LSPrivilegeViewModel

internal enum class GhostlockPage {
    Main,
    Advanced,
    About,
    Parameters,
    LoadConfig,
    Builtin,
    UserProfileDetail,
    ProfileOverride,
    AdvancedOverride,
}

internal fun currentGhostlockPage(state: LSPrivilegeUiState): GhostlockPage = when {
    state.profileOverrideVisible && state.advancedOverrideVisible -> GhostlockPage.AdvancedOverride
    state.profileOverrideVisible -> GhostlockPage.ProfileOverride
    state.parametersVisible && state.loadConfigVisible && state.builtinScreenVisible -> GhostlockPage.Builtin
    state.parametersVisible && state.loadConfigVisible && state.userProfileDetail != null ->
        GhostlockPage.UserProfileDetail
    state.parametersVisible && state.loadConfigVisible -> GhostlockPage.LoadConfig
    state.parametersVisible -> GhostlockPage.Parameters
    state.aboutVisible -> GhostlockPage.About
    state.advancedScreenVisible -> GhostlockPage.Advanced
    else -> GhostlockPage.Main
}

private const val ShizukuPackage = "moe.shizuku.privileged.api"

@Composable
internal fun GhostlockRoute() {
    val context = LocalContext.current
    val appContext = context.applicationContext
    val viewModel: LSPrivilegeViewModel = viewModel(
        factory = remember(appContext) {
            object : ViewModelProvider.Factory {
                @Suppress("UNCHECKED_CAST")
                override fun <T : ViewModel> create(modelClass: Class<T>): T {
                    return LSPrivilegeViewModel(
                        AndroidLSPrivilegeRepository(appContext),
                    ) as T
                }
            }
        },
    )
    val state by viewModel.state.collectAsStateWithLifecycle()

    LaunchedEffect(viewModel) { viewModel.initialize() }

    val lifecycleOwner = LocalLifecycleOwner.current
    DisposableEffect(lifecycleOwner, viewModel) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) viewModel.refreshAccessStatus()
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    var pendingDocumentRequest by remember { mutableStateOf<DocumentRequest?>(null) }

    val singleDocumentPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument(),
    ) { uri: Uri? ->
        val request = pendingDocumentRequest
        pendingDocumentRequest = null
        if (uri != null && request != null) {
            viewModel.onDocumentResult(request, uri.toString())
        }
    }
    val multipleDocumentsPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenMultipleDocuments(),
    ) { uris: List<Uri> ->
        val request = pendingDocumentRequest
        pendingDocumentRequest = null
        if (uris.isNotEmpty() && request != null) {
            viewModel.onDocumentsResult(request, uris.map(Uri::toString))
        }
    }
    val folderPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri: Uri? ->
        viewModel.onDebugExportLocationPicked(uri?.let(::documentTreeRelativePath))
    }
    val profileDocumentCreator = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream"),
    ) { uri: Uri? ->
        viewModel.onExportProfileDocumentPicked(uri?.toString())
    }

    LaunchedEffect(viewModel, context) {
        viewModel.effects.collect { effect ->
            when (effect) {
                is LSPrivilegeEffect.PickDocument -> {
                    pendingDocumentRequest = effect.request
                    val mimeTypes = when (effect.request) {
                        DocumentRequest.ImportOffsetsHocon ->
                            arrayOf("text/plain", "application/octet-stream")

                        DocumentRequest.ImportOffsetsJson ->
                            arrayOf("application/json", "text/plain", "application/octet-stream")

                        else -> arrayOf("*/*")
                    }
                    when (effect.request) {
                        DocumentRequest.ImportOffsetsHocon,
                        DocumentRequest.ImportOffsetsJson -> multipleDocumentsPicker.launch(mimeTypes)

                        else -> singleDocumentPicker.launch(mimeTypes)
                    }
                }

                LSPrivilegeEffect.PickDebugFolder -> folderPicker.launch(null)

                is LSPrivilegeEffect.CreateProfileDocument ->
                    profileDocumentCreator.launch(effect.suggestedName)

                is LSPrivilegeEffect.Share -> shareProfile(context, effect.uri.toUri())

                is LSPrivilegeEffect.Toast ->
                    Toast.makeText(context, effect.resourceId, Toast.LENGTH_SHORT).show()

                is LSPrivilegeEffect.Clipboard -> {
                    context.getSystemService(ClipboardManager::class.java)
                        ?.setPrimaryClip(ClipData.newPlainText("zsu-ghostlock-log", effect.text))
                }

                is LSPrivilegeEffect.KeepScreenAwake -> {
                    val window = context.findActivity()?.window
                    if (effect.enabled) {
                        window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    } else {
                        window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    }
                }

                LSPrivilegeEffect.OpenShizuku -> runCatching {
                    context.packageManager.getLaunchIntentForPackage(ShizukuPackage)
                        ?.let(context::startActivity)
                }
            }
        }
    }

    val page = currentGhostlockPage(state)
    val backEnabled = state.executionSheetVisible ||
        state.overwriteDialogVisible ||
        state.dialogVisible ||
        state.userProfileDeleteTarget != null ||
        page != GhostlockPage.Main

    BackHandler(enabled = backEnabled) {
        when {
            state.executionSheetVisible -> {
                if (state.executionSheetDismissible) viewModel.onCloseExecutionSheet()
            }

            state.overwriteDialogVisible -> viewModel.onOverwriteDismiss()
            state.dialogVisible -> viewModel.onDialogDismiss()
            state.userProfileDeleteTarget != null -> viewModel.onUserProfileDeleteDismiss()
            else -> when (page) {
                GhostlockPage.Advanced -> viewModel.onCloseAdvanced()
                GhostlockPage.About -> viewModel.onCloseAbout()
                GhostlockPage.Parameters -> viewModel.onCloseParameters()
                GhostlockPage.LoadConfig -> viewModel.onCloseLoadConfig()
                GhostlockPage.Builtin -> viewModel.onCloseBuiltinProfiles()
                GhostlockPage.UserProfileDetail -> viewModel.onCloseUserProfileDetail()
                GhostlockPage.ProfileOverride -> viewModel.onCloseProfileOverrides()
                GhostlockPage.AdvancedOverride -> viewModel.onCloseAdvancedOverrides()
                GhostlockPage.Main -> Unit
            }
        }
    }

    val actions = remember(viewModel) {
        object : LSPrivilegeActions {
            override fun onRun() = viewModel.onRun()
            override fun onProfileInvalid() = viewModel.onProfileInvalid()
            override fun onStatusClick() = viewModel.onStatusClick()
            override fun onCloseExecutionSheet() = viewModel.onCloseExecutionSheet()
            override fun onCopyLogs() = viewModel.copyLogs()
            override fun onImportOffsetsHocon() = viewModel.importOffsetsHocon()
            override fun onImportOffsetsJson() = viewModel.importOffsetsJson()
            override fun onDocumentsResult(request: DocumentRequest, uris: List<String>) =
                viewModel.onDocumentsResult(request, uris)

            override fun onParseOta() = viewModel.promptParseUrl()
            override fun onParseImage() = viewModel.parseOffsets()
            override fun onCpuPairSelected(index: Int) = viewModel.selectCpuPair(index)
            override fun onStrategySelected(index: Int) = viewModel.selectStrategy(index)
            override fun onSafeModeChanged(enabled: Boolean) = viewModel.toggleSafeMode(enabled)
            override fun onForceAttackTestChanged(enabled: Boolean) =
                viewModel.toggleForceAttackTest(enabled)

            override fun onShizukuChanged(enabled: Boolean) = viewModel.toggleShizuku(enabled)
            override fun onOpenManagerPicker() = viewModel.onOpenManagerPicker()
            override fun onCloseManagerPicker() = viewModel.onCloseManagerPicker()
            override fun onManagerSelected(pkg: String?) = viewModel.onManagerSelected(pkg)
            override fun onDialogItemSelected(index: Int) = viewModel.onDialogItemSelected(index)
            override fun onDialogInputChange(value: String) = viewModel.onDialogInputChange(value)
            override fun onDialogConfirm(value: String) = viewModel.onDialogConfirm(value)
            override fun onDialogDismiss() = viewModel.onDialogDismiss()
            override fun onDialogDismissFinished() = viewModel.onDialogDismissFinished()
            override fun onOverwriteConfirm() = viewModel.onOverwriteConfirm()
            override fun onOverwriteDismiss() = viewModel.onOverwriteDismiss()
            override fun onExecutionFieldChanged(path: String, value: String) =
                viewModel.updateExecutionField(path, value)

            override fun onRouteChanged(index: Int) = viewModel.onRouteChanged(index)
            override fun onFallbackChanged(index: Int) = viewModel.onFallbackChanged(index)
            override fun onExportProfile() = viewModel.onExportProfile()
            override fun onSaveProfileEdits() = viewModel.onSaveProfileEdits()
            override fun onSaveProfileAs() = viewModel.onSaveProfileAs()
            override fun onExportProfileEdits() = viewModel.onExportProfileEdits()
            override fun onRevertProfileEdits() = viewModel.onRevertProfileEdits()
            override fun onOpenAdvanced() = viewModel.onOpenAdvanced()
            override fun onCloseAdvanced() = viewModel.onCloseAdvanced()
            override fun onShowAbout() = viewModel.onShowAbout()
            override fun onCloseAbout() = viewModel.onCloseAbout()
            override fun onDebugExportChanged(enabled: Boolean) =
                viewModel.onDebugExportChanged(enabled)

            override fun onDebugExportLocationPick() = viewModel.onDebugExportLocationPick()
            override fun onDebugKernelLogChanged(enabled: Boolean) =
                viewModel.onDebugKernelLogChanged(enabled)

            override fun onOpenParameters() = viewModel.onOpenParameters()
            override fun onCloseParameters() = viewModel.onCloseParameters()
            override fun onOpenLoadConfig() = viewModel.onOpenLoadConfig()
            override fun onCloseLoadConfig() = viewModel.onCloseLoadConfig()
            override fun onOpenUserProfileDetail(name: String) =
                viewModel.onOpenUserProfileDetail(name)

            override fun onCloseUserProfileDetail() = viewModel.onCloseUserProfileDetail()
            override fun onLoadUserProfile(name: String) = viewModel.onLoadUserProfile(name)
            override fun onUnloadUserProfile() = viewModel.onUnloadUserProfile()
            override fun onEditUserProfile(name: String) = viewModel.onEditUserProfile(name)
            override fun onUserProfileRename(name: String) = viewModel.onUserProfileRename(name)
            override fun onUserProfileExport(name: String) = viewModel.onUserProfileExport(name)
            override fun onConvertUserProfile(name: String) = viewModel.onConvertUserProfile(name)
            override fun onUserProfileDelete(name: String) = viewModel.onUserProfileDelete(name)
            override fun onUserProfileDeleteConfirm() = viewModel.onUserProfileDeleteConfirm()
            override fun onUserProfileDeleteDismiss() = viewModel.onUserProfileDeleteDismiss()
            override fun onOpenBuiltinProfiles() = viewModel.onOpenBuiltinProfiles()
            override fun onCloseBuiltinProfiles() = viewModel.onCloseBuiltinProfiles()
            override fun onSelectBuiltinProfile(release: String?) =
                viewModel.onSelectBuiltinProfile(release)

            override fun onOpenProfileOverrides() = viewModel.onOpenProfileOverrides()
            override fun onCloseProfileOverrides() = viewModel.onCloseProfileOverrides()
            override fun onOpenAdvancedOverrides() = viewModel.onOpenAdvancedOverrides()
            override fun onCloseAdvancedOverrides() = viewModel.onCloseAdvancedOverrides()
            override fun onProfileOverrideChanged(path: String, value: String) =
                viewModel.onProfileOverrideChanged(path, value)
        }
    }

    Box(modifier = Modifier.fillMaxSize()) {
        when (page) {
            GhostlockPage.Main -> GhostlockMainScreen(state, actions)
            GhostlockPage.Advanced -> GhostlockAdvancedScreen(state, actions)
            GhostlockPage.About -> GhostlockAboutScreen(actions)
            GhostlockPage.Parameters -> GhostlockParametersScreen(state, actions)
            GhostlockPage.LoadConfig -> GhostlockLoadConfigScreen(state, actions)
            GhostlockPage.Builtin -> GhostlockBuiltinScreen(state, actions)
            GhostlockPage.UserProfileDetail -> GhostlockUserProfileDetailScreen(state, actions)
            GhostlockPage.ProfileOverride -> GhostlockProfileOverrideScreen(state, actions)
            GhostlockPage.AdvancedOverride -> GhostlockAdvancedOverrideScreen(state, actions)
        }
        GhostlockOverlays(state, actions)
    }
}

private fun sharedUriPermission(context: Context, intent: Intent, uri: Uri) {
    intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    intent.putExtra(Intent.EXTRA_STREAM, uri)
    val chooser = Intent.createChooser(intent, context.getString(R.string.export_share))
    if (context !is Activity) chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    runCatching { context.startActivity(chooser) }
}

private fun shareProfile(context: Context, uri: Uri) {
    val intent = Intent(Intent.ACTION_SEND).apply {
        type = "text/plain"
    }
    sharedUriPermission(context, intent, uri)
}

private fun documentTreeRelativePath(uri: Uri): String? {
    val documentId = runCatching { DocumentsContract.getTreeDocumentId(uri) }.getOrNull()
        ?: return null
    if (!documentId.startsWith("primary:")) return null
    return documentId.substringAfter(':').trim('/').ifEmpty { null }
}

internal fun Context.findActivity(): Activity? {
    var current: Context? = this
    while (current is ContextWrapper) {
        if (current is Activity) return current
        current = current.baseContext
    }
    return current as? Activity
}
