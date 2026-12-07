package com.geode.launcher.gdps

import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CheckboxDefaults
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.net.toUri
import androidx.lifecycle.viewmodel.compose.viewModel
import com.geode.launcher.R
import com.geode.launcher.preferences.SettingsActivity
import com.geode.launcher.utils.LaunchUtils

/** The launcher's home screen: pick a GD version, install/update it and press PLAY. */
class GDPSActivity : ComponentActivity() {
    private var returnError by mutableStateOf<String?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
        )
        super.onCreate(savedInstanceState)
        GDPSStore.init(this)
        readReturnError(intent)

        setContent {
            MaterialTheme(colorScheme = darkColorScheme(primary = GDPSTheme.accent, background = GDPSTheme.bg, surface = GDPSTheme.panel)) {
                GDPSLauncherScreen(returnError = returnError, onDismissReturnError = { returnError = null })
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        readReturnError(intent)
    }

    /** The game sends players back here with a reason if it couldn't start. */
    private fun readReturnError(intent: Intent?) {
        intent ?: return
        val error = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.getSerializableExtra(LaunchUtils.LAUNCHER_KEY_RETURN_ERROR, LaunchUtils.LauncherError::class.java)
        } else {
            @Suppress("DEPRECATION")
            intent.getSerializableExtra(LaunchUtils.LAUNCHER_KEY_RETURN_ERROR) as? LaunchUtils.LauncherError
        } ?: return
        val message = intent.getStringExtra(LaunchUtils.LAUNCHER_KEY_RETURN_MESSAGE)

        returnError = when (error) {
            LaunchUtils.LauncherError.LINKER_NEEDS_32BIT,
            LaunchUtils.LauncherError.LINKER_NEEDS_64BIT ->
                "This game build doesn't match your device (${LaunchUtils.applicationArchitecture}). Ask for a build that supports it."
            LaunchUtils.LauncherError.CRASHED -> "The game crashed.\n\n${message ?: ""}".trim()
            else -> "The game couldn't start.\n\n${message ?: ""}".trim()
        }

        intent.removeExtra(LaunchUtils.LAUNCHER_KEY_RETURN_ERROR)
    }
}

private val cardShape = RoundedCornerShape(12.dp)
private val smallShape = RoundedCornerShape(10.dp)

private fun openUrl(context: Context, url: String) {
    runCatching {
        context.startActivity(Intent(Intent.ACTION_VIEW, url.toUri()).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}

@Composable
fun GDPSLauncherScreen(
    returnError: String?,
    onDismissReturnError: () -> Unit,
    model: GDPSViewModel = viewModel(),
) {
    Box(
        Modifier
            .fillMaxSize()
            .background(GDPSTheme.bg)
    ) {
        Column(Modifier.fillMaxSize()) {
            Column(
                Modifier
                    .weight(1f)
                    .verticalScroll(rememberScrollState())
                    .statusBarsPadding()
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Header(model)
                Banners(model)
                model.visibleAnnouncements.forEach { AnnouncementCard(it, onDismiss = { model.dismiss(it) }) }
                VersionChips(model)
                val game = model.selectedGame
                if (game != null) {
                    Hero(model, game)
                    BuildPicker(model, game)
                    val notes = model.selectedBuild(game)?.notes ?: model.manifest?.news
                    if (!notes.isNullOrBlank()) NotesCard(notes)
                } else if (!model.loading) {
                    EmptyState(model)
                }
                Text(
                    "Launcher ${model.launcherVersion}",
                    fontSize = 11.sp,
                    color = GDPSTheme.muted.copy(alpha = 0.6f),
                    modifier = Modifier.align(Alignment.CenterHorizontally)
                )
            }
            BottomBar(model)
        }
    }

    model.errorMessage?.let { msg ->
        AlertDialog(
            onDismissRequest = { model.errorMessage = null },
            confirmButton = { TextButton(onClick = { model.errorMessage = null }) { Text("OK") } },
            title = { Text("Something went wrong") },
            text = { Text(msg) },
            containerColor = GDPSTheme.panel,
        )
    }

    if (returnError != null) {
        AlertDialog(
            onDismissRequest = onDismissReturnError,
            confirmButton = { TextButton(onClick = onDismissReturnError) { Text("OK") } },
            title = { Text("Couldn't start the game") },
            text = { Text(returnError, maxLines = 12, overflow = TextOverflow.Ellipsis) },
            containerColor = GDPSTheme.panel,
        )
    }
}

@Composable
private fun Header(model: GDPSViewModel) {
    val context = LocalContext.current
    Row(verticalAlignment = Alignment.CenterVertically) {
        Image(
            painterResource(R.drawable.gdps_logo),
            contentDescription = null,
            modifier = Modifier
                .size(36.dp)
                .clip(RoundedCornerShape(8.dp))
        )
        Column(
            Modifier
                .padding(start = 10.dp)
                .weight(1f)) {
            Text(GDPSConfig.NAME, fontSize = 17.sp, fontWeight = FontWeight.Bold, color = GDPSTheme.text)
            Text(
                if (model.loading) "Checking for updates…" else if (model.offline) "Offline" else "Geometry Dash private server",
                fontSize = 11.sp, color = GDPSTheme.muted, maxLines = 1
            )
        }
        GDPSConfig.WEBSITE_URL?.let { url ->
            SquareButton(R.drawable.icon_link) { openUrl(context, url) }
            Spacer(Modifier.width(8.dp))
        }
        SquareButton(R.drawable.icon_refresh) { model.refresh() }
        Spacer(Modifier.width(8.dp))
        SquareButton(R.drawable.icon_settings) {
            context.startActivity(Intent(context, SettingsActivity::class.java))
        }
    }
}

@Composable
private fun SquareButton(icon: Int, onClick: () -> Unit) {
    Box(
        Modifier
            .size(38.dp)
            .clip(smallShape)
            .background(GDPSTheme.card)
            .border(1.dp, GDPSTheme.border, smallShape)
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center
    ) {
        Icon(painterResource(icon), contentDescription = null, tint = GDPSTheme.muted, modifier = Modifier.size(20.dp))
    }
}

@Composable
private fun Banners(model: GDPSViewModel) {
    val context = LocalContext.current
    model.launcherUpdate?.let { update ->
        Banner(
            icon = R.drawable.icon_update, color = GDPSTheme.warn, bg = GDPSTheme.warnBg,
            text = "Launcher ${update.version} is available" + (update.notes?.let { " — $it" } ?: ""),
            button = "Update"
        ) {
            if (!model.updateLauncher(context)) {
                update.url?.let { openUrl(context, it) }
            }
        }
    }
    model.ipBan?.let { ban ->
        val reason = ban.reason.ifBlank { "no reason given" }
        Banner(
            icon = R.drawable.icon_cloud_alert, color = GDPSTheme.danger, bg = GDPSTheme.dangerBg,
            text = "Your IP address is banned ($reason, ends ${ban.ends}). You can still download the game, but online features won't work.",
            button = "Appeal"
        ) { openUrl(context, ban.appealUrl.ifBlank { "https://unnamedgdps.cc.cd/appeal/" }) }
    }
    if (model.offline) {
        Banner(
            icon = R.drawable.icon_cloud_alert, color = GDPSTheme.danger, bg = GDPSTheme.dangerBg,
            text = if (model.manifest != null) "Can't reach the server. Showing saved info." else "Can't reach the server.",
            button = "Retry"
        ) { model.refresh() }
    }
}

@Composable
private fun Banner(icon: Int, color: Color, bg: Color, text: String, button: String?, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .clip(smallShape)
            .background(bg)
            .border(1.dp, color.copy(alpha = 0.8f), smallShape)
            .padding(10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Icon(painterResource(icon), contentDescription = null, tint = color, modifier = Modifier.size(18.dp))
        Text(
            text, color = color, fontSize = 12.sp, fontWeight = FontWeight.Medium, maxLines = 4,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier
                .weight(1f)
                .padding(horizontal = 8.dp)
        )
        if (button != null) {
            Box(
                Modifier
                    .clip(RoundedCornerShape(8.dp))
                    .background(color)
                    .clickable(onClick = onClick)
                    .padding(horizontal = 12.dp, vertical = 6.dp)
            ) {
                Text(button, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, color = Color(0xFF1D1600))
            }
        }
    }
}

@Composable
private fun AnnouncementCard(a: GDPSAnnouncement, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val (icon, color) = when (a.style?.lowercase()) {
        "event" -> R.drawable.icon_resume to GDPSTheme.event
        "warning" -> R.drawable.icon_warning to GDPSTheme.warn
        else -> R.drawable.icon_info to GDPSTheme.accent
    }
    Row(
        Modifier
            .fillMaxWidth()
            .clip(cardShape)
            .background(GDPSTheme.card)
            .border(1.dp, color.copy(alpha = 0.45f), cardShape)
            .padding(12.dp)
    ) {
        Icon(painterResource(icon), contentDescription = null, tint = color, modifier = Modifier.size(20.dp))
        Column(
            Modifier
                .weight(1f)
                .padding(horizontal = 10.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            a.title?.takeIf { it.isNotBlank() }?.let {
                Text(it, fontSize = 14.sp, fontWeight = FontWeight.Bold, color = GDPSTheme.text)
            }
            Text(a.message, fontSize = 13.sp, color = GDPSTheme.soft)
            a.linkUrl?.let { url ->
                Box(
                    Modifier
                        .padding(top = 4.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(color)
                        .clickable { openUrl(context, url) }
                        .padding(horizontal = 12.dp, vertical = 6.dp)
                ) {
                    Text(
                        (a.linkText?.takeIf { it.isNotBlank() } ?: "Open") + "  ↗",
                        fontSize = 12.sp, fontWeight = FontWeight.SemiBold, color = GDPSTheme.accentText
                    )
                }
            }
        }
        if (a.dismissible != false) {
            Box(
                Modifier
                    .size(24.dp)
                    .clip(RoundedCornerShape(6.dp))
                    .clickable(onClick = onDismiss),
                contentAlignment = Alignment.Center
            ) {
                Icon(painterResource(R.drawable.icon_close_small), contentDescription = "Dismiss", tint = GDPSTheme.muted)
            }
        }
    }
}

@Composable
private fun VersionChips(model: GDPSViewModel) {
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text("VERSIONS", fontSize = 10.sp, fontWeight = FontWeight.Bold, color = GDPSTheme.muted)
        if (model.games.isEmpty()) {
            Text(
                if (model.loading) "Loading…" else "No Android builds yet.",
                fontSize = 13.sp, color = GDPSTheme.muted
            )
            return
        }
        Row(
            Modifier.horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            model.games.forEach { game ->
                val selected = game.id == model.selectedGame?.id
                val color = GDPSTheme.fromHex(game.color) ?: GDPSTheme.accent
                Row(
                    Modifier
                        .widthIn(min = 150.dp)
                        .clip(smallShape)
                        .background(if (selected) GDPSTheme.card else GDPSTheme.panel)
                        .border(1.dp, if (selected) color else GDPSTheme.border, smallShape)
                        .clickable { model.selectGame(game.id) }
                        .padding(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Box(
                        Modifier
                            .size(34.dp)
                            .clip(RoundedCornerShape(8.dp))
                            .background(color),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(game.badge, fontSize = 12.sp, fontWeight = FontWeight.Bold, color = GDPSTheme.accentText)
                    }
                    Column(Modifier.padding(start = 8.dp)) {
                        Text(game.name, fontSize = 13.sp, fontWeight = FontWeight.SemiBold, color = GDPSTheme.text, maxLines = 1)
                        Text(model.statusText(game), fontSize = 10.sp, color = GDPSTheme.muted, maxLines = 1)
                    }
                }
            }
        }
    }
}

@Composable
private fun Hero(model: GDPSViewModel, game: GDPSGame) {
    val inst = model.installedFor(game)
    var menu by remember { mutableStateOf(false) }
    var confirmUninstall by remember { mutableStateOf(false) }

    Box(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .background(Brush.linearGradient(listOf(Color(0xFF1E3A2A), Color(0xFF1A1D2B))))
            .border(1.dp, GDPSTheme.border, RoundedCornerShape(14.dp))
            .padding(16.dp)
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(game.name, fontSize = 24.sp, fontWeight = FontWeight.Bold, color = GDPSTheme.text, maxLines = 1)
            game.description?.takeIf { it.isNotBlank() }?.let {
                Text(it, fontSize = 12.sp, color = GDPSTheme.soft, maxLines = 2, overflow = TextOverflow.Ellipsis)
            }
            val (pillText, pillColor) = when {
                inst == null -> "Not installed" to GDPSTheme.muted
                model.statusText(game) == "Update available" -> "Update available" to GDPSTheme.warn
                else -> "Installed · ${inst.version}" to GDPSTheme.accent
            }
            Text(
                pillText, fontSize = 11.sp, fontWeight = FontWeight.SemiBold, color = pillColor,
                modifier = Modifier
                    .padding(top = 4.dp)
                    .clip(RoundedCornerShape(50))
                    .background(pillColor.copy(alpha = 0.15f))
                    .padding(horizontal = 10.dp, vertical = 4.dp)
            )
        }
        if (inst != null) {
            Box(Modifier.align(Alignment.TopEnd)) {
                Box(
                    Modifier
                        .size(32.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .clickable(enabled = !model.isBusy) { menu = true },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(painterResource(R.drawable.icon_more_vert), contentDescription = "More", tint = GDPSTheme.soft)
                }
                DropdownMenu(expanded = menu, onDismissRequest = { menu = false }, containerColor = GDPSTheme.card) {
                    DropdownMenuItem(
                        text = { Text("Uninstall", color = GDPSTheme.danger) },
                        onClick = { menu = false; confirmUninstall = true }
                    )
                }
            }
        }
    }

    if (confirmUninstall) {
        AlertDialog(
            onDismissRequest = { confirmUninstall = false },
            title = { Text("Uninstall ${game.name}?") },
            text = { Text("The game files are removed. Your saves stay on this device.") },
            confirmButton = {
                TextButton(onClick = { confirmUninstall = false; model.uninstall(game) }) {
                    Text("Uninstall", color = GDPSTheme.danger)
                }
            },
            dismissButton = { TextButton(onClick = { confirmUninstall = false }) { Text("Cancel") } },
            containerColor = GDPSTheme.panel,
        )
    }
}

@Composable
private fun BuildPicker(model: GDPSViewModel, game: GDPSGame) {
    var open by remember { mutableStateOf(false) }
    val selected = model.selectedBuild(game)
    val inst = model.installedFor(game)

    Box {
        Row(
            Modifier
                .fillMaxWidth()
                .clip(smallShape)
                .background(GDPSTheme.card)
                .border(1.dp, GDPSTheme.border, smallShape)
                .clickable(enabled = !model.isBusy && game.builds.size > 1) { open = true }
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text("Build", fontSize = 12.sp, color = GDPSTheme.muted)
            Spacer(Modifier.width(10.dp))
            Text(
                selected?.label ?: "—", fontSize = 13.sp, fontWeight = FontWeight.Medium, color = GDPSTheme.text,
                maxLines = 1, modifier = Modifier.weight(1f)
            )
            if (selected != null && selected == game.latest) {
                Text("latest", fontSize = 10.sp, fontWeight = FontWeight.SemiBold, color = GDPSTheme.accent)
            }
            if (game.builds.size > 1) {
                Text("  ▾", fontSize = 12.sp, color = GDPSTheme.muted)
            }
        }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }, containerColor = GDPSTheme.card) {
            game.builds.forEach { build ->
                val suffix = buildString {
                    if (build == game.latest) append("  ·  latest")
                    if (inst?.version == build.version) append("  ·  installed")
                }
                DropdownMenuItem(
                    text = { Text(build.label + suffix, color = GDPSTheme.text, fontSize = 13.sp) },
                    onClick = { open = false; model.pickBuild(game, build) }
                )
            }
        }
    }
}

@Composable
private fun NotesCard(notes: String) {
    Column(
        Modifier
            .fillMaxWidth()
            .clip(cardShape)
            .background(GDPSTheme.panel)
            .border(1.dp, GDPSTheme.border, cardShape)
            .padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Text("WHAT'S NEW", fontSize = 10.sp, fontWeight = FontWeight.Bold, color = GDPSTheme.muted)
        Text(notes, fontSize = 13.sp, color = GDPSTheme.soft)
    }
}

@Composable
private fun EmptyState(model: GDPSViewModel) {
    Column(
        Modifier
            .fillMaxWidth()
            .clip(cardShape)
            .background(GDPSTheme.panel)
            .border(1.dp, GDPSTheme.border, cardShape)
            .padding(20.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Text(
            if (model.offline && model.manifest == null) "Couldn't load the version list" else "No Android version yet",
            fontSize = 15.sp, fontWeight = FontWeight.SemiBold, color = GDPSTheme.text
        )
        Text(
            if (model.offline && model.manifest == null) "Check your connection and tap refresh."
            else "The Android build of the game isn't out yet. Check back soon!",
            fontSize = 12.sp, color = GDPSTheme.muted
        )
    }
}

@Composable
private fun BottomBar(model: GDPSViewModel) {
    val context = LocalContext.current
    val game = model.selectedGame

    Column(
        Modifier
            .fillMaxWidth()
            .background(GDPSTheme.panel)
            .border(BorderStroke(1.dp, GDPSTheme.border))
            .navigationBarsPadding()
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        model.busyText?.let { text ->
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(text, fontSize = 12.sp, color = GDPSTheme.soft, modifier = Modifier.weight(1f), maxLines = 1)
                model.progress?.let { Text("${(it * 100).toInt()}%", fontSize = 12.sp, color = GDPSTheme.muted) }
            }
            val p = model.progress
            if (p != null) {
                LinearProgressIndicator(
                    progress = { p }, color = GDPSTheme.accent, trackColor = GDPSTheme.border,
                    modifier = Modifier.fillMaxWidth()
                )
            } else {
                LinearProgressIndicator(color = GDPSTheme.accent, trackColor = GDPSTheme.border, modifier = Modifier.fillMaxWidth())
            }
        }

        if (game != null && model.geodeAvailable(game)) {
            GeodeToggle(model, game)
        }

        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            val action = game?.let { model.action(it) }
            val label = when {
                model.isBusy -> "WORKING…"
                game == null -> "PLAY"
                action == GDPSViewModel.Action.INSTALL -> "INSTALL"
                action == GDPSViewModel.Action.UPDATE -> "UPDATE"
                action == GDPSViewModel.Action.SWITCH -> "INSTALL ${model.selectedBuild(game)?.version ?: ""}".trim()
                else -> "PLAY"
            }
            Button(
                onClick = { model.primary(context) },
                enabled = game != null && game.builds.isNotEmpty() && !model.isBusy,
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = GDPSTheme.accent,
                    contentColor = GDPSTheme.accentText,
                    disabledContainerColor = GDPSTheme.card,
                    disabledContentColor = GDPSTheme.muted,
                ),
                modifier = Modifier
                    .weight(1f)
                    .height(52.dp)
            ) {
                if (action == GDPSViewModel.Action.PLAY && !model.isBusy) {
                    Icon(painterResource(R.drawable.icon_play_arrow), contentDescription = null, modifier = Modifier.size(22.dp))
                    Spacer(Modifier.width(6.dp))
                } else if (!model.isBusy && game != null) {
                    Icon(painterResource(R.drawable.icon_download), contentDescription = null, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.width(6.dp))
                }
                Text(label, fontSize = 16.sp, fontWeight = FontWeight.Bold)
            }
            if (model.isBusy) {
                Button(
                    onClick = { model.cancel() },
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = GDPSTheme.card, contentColor = GDPSTheme.soft),
                    modifier = Modifier.height(52.dp)
                ) { Text("Cancel") }
            }
        }
    }
}

@Composable
private fun GeodeToggle(model: GDPSViewModel, game: GDPSGame) {
    val on = model.isGeodeOn(game)
    Row(
        Modifier
            .fillMaxWidth()
            .clip(smallShape)
            .clickable(enabled = !model.isBusy) { model.setGeode(game, !on) }
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Checkbox(
            checked = on,
            onCheckedChange = { model.setGeode(game, it) },
            enabled = !model.isBusy,
            colors = CheckboxDefaults.colors(
                checkedColor = GDPSTheme.accent,
                uncheckedColor = GDPSTheme.muted,
                checkmarkColor = GDPSTheme.accentText,
            )
        )
        Column(Modifier.weight(1f)) {
            Text("Launch with Geode", fontSize = 14.sp, fontWeight = FontWeight.SemiBold, color = GDPSTheme.text)
            Text(
                if (on) model.geodeLabel(game) else "Mod loader · off",
                fontSize = 11.sp, color = GDPSTheme.muted, maxLines = 1
            )
        }
    }
}
