package com.geode.launcher.gdps

import android.app.Application
import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.geode.launcher.BuildConfig
import com.geode.launcher.main.LauncherUpdater
import com.geode.launcher.main.onLaunch
import com.geode.launcher.utils.DownloadUtils
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.Request
import okhttp3.coroutines.executeAsync
import java.io.File
import java.io.IOException

class GDPSViewModel(application: Application) : AndroidViewModel(application) {
    enum class Action { INSTALL, UPDATE, SWITCH, PLAY }

    var manifest by mutableStateOf<GDPSManifest?>(null)
        private set
    var offline by mutableStateOf(false)
        private set
    var loading by mutableStateOf(false)
        private set
    var installed by mutableStateOf<Map<String, GDPSInstalled>>(emptyMap())
        private set
    var selectedGameId by mutableStateOf<String?>(null)
        private set
    /** The build picked in the dropdown, per game. */
    private var pickedBuilds by mutableStateOf<Map<String, String>>(emptyMap())
    var dismissed by mutableStateOf<Set<String>>(emptySet())
        private set
    var geodeEnabled by mutableStateOf<Set<String>>(emptySet())
        private set

    var busyText by mutableStateOf<String?>(null)
        private set
    var progress by mutableStateOf<Float?>(null)
        private set
    var errorMessage by mutableStateOf<String?>(null)

    /** Set when this device's IP address is banned from the server (downloads still work). */
    data class IpBan(val reason: String, val ends: String, val appealUrl: String)
    var ipBan by mutableStateOf<IpBan?>(null)
        private set

    private var job: Job? = null
    private var mandatoryUpdateStarted = false

    val launcherVersion: String = BuildConfig.VERSION_NAME

    init {
        installed = GDPSStore.loadInstalled()
        dismissed = GDPSStore.dismissedAnnouncements
        geodeEnabled = GDPSStore.geodeEnabled
        // show the cached manifest right away, then refresh it
        GDPSStore.manifestCache.takeIf { it.exists() }?.let { cache ->
            runCatching { GDPSManifest.parse(cache.readText()) }.getOrNull()?.let { applyManifest(it) }
        }
        refresh()
    }

    val games: List<GDPSGame> get() = manifest?.androidGames ?: emptyList()

    val selectedGame: GDPSGame? get() = games.firstOrNull { it.id == selectedGameId } ?: games.firstOrNull()

    val launcherUpdate: GDPSLauncherRelease?
        get() = manifest?.androidLauncher?.takeIf { gdpsVersionIsNewer(it.version, launcherVersion) }

    val visibleAnnouncements: List<GDPSAnnouncement>
        get() = manifest?.announcements?.filter { !it.isExpired && (it.dismissible == false || it.id !in dismissed) }
            ?: emptyList()

    val isBusy: Boolean get() = busyText != null

    fun refresh() {
        if (loading) return
        loading = true
        checkBan()
        viewModelScope.launch {
            try {
                val text = withContext(Dispatchers.IO) {
                    val request = Request.Builder()
                        .url(GDPSConfig.MANIFEST_URL)
                        .header("Cache-Control", "no-cache")
                        .build()
                    GDPSInstaller.httpClient.newCall(request).executeAsync().use { response ->
                        if (!response.isSuccessful) throw IOException("HTTP ${response.code}")
                        response.body.string()
                    }
                }
                val parsed = GDPSManifest.parse(text)
                withContext(Dispatchers.IO) { GDPSStore.manifestCache.writeText(text) }
                offline = false
                applyManifest(parsed)
                maybeStartMandatoryUpdate()
            } catch (e: Exception) {
                e.printStackTrace()
                offline = true
            } finally {
                loading = false
            }
        }
    }

    private fun checkBan() {
        viewModelScope.launch {
            val text = withContext(Dispatchers.IO) {
                runCatching {
                    val request = Request.Builder().url(GDPSConfig.BAN_STATUS_URL).header("Cache-Control", "no-cache").build()
                    GDPSInstaller.httpClient.newCall(request).executeAsync().use { if (it.isSuccessful) it.body.string() else null }
                }.getOrNull()
            } ?: return@launch
            val values = text.lines().mapNotNull { line ->
                val eq = line.indexOf('=')
                if (eq > 0) line.substring(0, eq) to line.substring(eq + 1) else null
            }.toMap()
            ipBan = if (values["ban"] == "ip") {
                IpBan(values["reason"].orEmpty(), values["ends"].orEmpty(), values["appeal"].orEmpty())
            } else {
                null
            }
        }
    }

    private fun applyManifest(m: GDPSManifest) {
        manifest = m
        val ids = m.androidGames.map { it.id }
        if (selectedGameId !in ids) {
            selectedGameId = GDPSStore.selectedGameId?.takeIf { it in ids } ?: ids.firstOrNull()
        }
    }

    fun selectGame(id: String) {
        if (isBusy) return
        selectedGameId = id
    }

    fun installedFor(game: GDPSGame): GDPSInstalled? = installed[game.id]

    /** The build the dropdown shows: what the player picked, else a pinned install, else the newest. */
    fun selectedBuild(game: GDPSGame): GDPSBuild? {
        pickedBuilds[game.id]?.let { v -> game.builds.firstOrNull { it.version == v }?.let { return it } }
        val inst = installed[game.id]
        if (inst != null && inst.pinned) {
            game.builds.firstOrNull { it.version == inst.version }?.let { return it }
        }
        return game.latest
    }

    fun pickBuild(game: GDPSGame, build: GDPSBuild) {
        pickedBuilds = pickedBuilds + (game.id to build.version)
    }

    fun action(game: GDPSGame): Action {
        val inst = installed[game.id] ?: return Action.INSTALL
        val build = selectedBuild(game) ?: return Action.PLAY
        if (build.version == inst.version) return Action.PLAY
        return if (build == game.latest) Action.UPDATE else Action.SWITCH
    }

    fun statusText(game: GDPSGame): String {
        val inst = installed[game.id] ?: return "Not installed"
        val latest = game.latest
        return if (latest != null && latest.version != inst.version && !inst.pinned) "Update available"
        else "Installed · ${inst.version}"
    }

    fun primary(context: Context) {
        val game = selectedGame ?: return
        when (action(game)) {
            Action.PLAY -> play(context, game)
            else -> install(context, game)
        }
    }

    private fun install(context: Context, game: GDPSGame) {
        val build = selectedBuild(game) ?: return
        if (isBusy) return
        job = viewModelScope.launch {
            try {
                busyText = "Preparing…"
                GDPSInstaller.install(
                    context.applicationContext, game, build,
                    pinned = build != game.latest,
                    onStatus = { busyText = it },
                    onProgress = { progress = it },
                )
                installed = GDPSStore.loadInstalled()
                pickedBuilds = pickedBuilds - game.id
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                e.printStackTrace()
                errorMessage = when (e) {
                    is GDPSInstaller.InstallException -> e.message
                    is IOException -> "Download failed: ${e.message ?: "network error"}"
                    else -> "Install failed: ${e.message ?: e.javaClass.simpleName}"
                }
            } finally {
                busyText = null
                progress = null
            }
        }
    }

    fun cancel() {
        job?.cancel()
        job = null
        busyText = null
        progress = null
    }

    fun uninstall(game: GDPSGame) {
        if (isBusy) return
        GDPSInstaller.uninstall(game.id)
        installed = GDPSStore.loadInstalled()
    }

    /** Geode can be offered for this game on this device. */
    fun geodeAvailable(game: GDPSGame): Boolean = game.androidGeode?.forPlatform(GDPSGeode.platform) != null

    fun isGeodeOn(game: GDPSGame) = game.id in geodeEnabled

    fun setGeode(game: GDPSGame, on: Boolean) {
        if (isBusy) return
        GDPSGeode.setEnabled(game.id, on)
        geodeEnabled = GDPSStore.geodeEnabled
    }

    fun geodeLabel(game: GDPSGame): String {
        val release = game.androidGeode ?: return ""
        val installedVer = GDPSGeode.installedVersion(game.id)
        return when {
            installedVer == null -> "${release.version} · downloads on PLAY"
            installedVer != release.version -> "update to ${release.version} on PLAY"
            else -> installedVer
        }
    }

    private fun play(context: Context, game: GDPSGame) {
        val inst = installed[game.id] ?: return
        if (!GDPSInstaller.isInstalledOk(context, inst)) {
            errorMessage = "${game.name} looks damaged. Reinstall it from the menu."
            return
        }

        val withGeode = isGeodeOn(game) && geodeAvailable(game)
        if (withGeode && GDPSGeode.needsDownload(game)) {
            if (isBusy) return
            job = viewModelScope.launch {
                try {
                    GDPSGeode.download(game, onStatus = { busyText = it }, onProgress = { progress = it })
                } catch (e: kotlinx.coroutines.CancellationException) {
                    throw e
                } catch (e: Exception) {
                    e.printStackTrace()
                    errorMessage = when (e) {
                        is GDPSInstaller.InstallException -> e.message
                        is IOException -> "Geode download failed: ${e.message ?: "network error"}"
                        else -> "Geode install failed: ${e.message ?: e.javaClass.simpleName}"
                    }
                    return@launch
                } finally {
                    busyText = null
                    progress = null
                }
                start(context, game)
            }
            return
        }

        start(context, game)
    }

    private fun start(context: Context, game: GDPSGame) {
        GDPSStore.selectedGameId = game.id
        onLaunch(context)
    }

    fun dismiss(a: GDPSAnnouncement) {
        dismissed = dismissed + a.id
        GDPSStore.dismissedAnnouncements = dismissed
    }

    private fun maybeStartMandatoryUpdate() {
        val update = launcherUpdate ?: return
        if (update.mandatory == true && !update.apk.isNullOrBlank() && !mandatoryUpdateStarted) {
            mandatoryUpdateStarted = true
            updateLauncher(getApplication())
        }
    }

    /** Downloads the new launcher APK and hands it to Android's installer (keeps all data). */
    fun updateLauncher(context: Context): Boolean {
        val update = launcherUpdate ?: return false
        val apk = update.apk?.takeIf { it.isNotBlank() } ?: return false
        if (isBusy) return true

        job = viewModelScope.launch {
            val file = File(GDPSStore.downloadsDir, "launcher-update.apk")
            try {
                busyText = "Downloading launcher ${update.version}…"
                progress = 0f
                val hash = withContext(Dispatchers.IO) {
                    DownloadUtils.downloadFile(GDPSInstaller.httpClient, GDPSInstaller.resolveUrl(apk), file) { done, total ->
                        progress = if (total > 0) (done.toFloat() / total).coerceIn(0f, 1f) else null
                    }
                }
                val expected = update.sha256?.trim()?.lowercase()
                if (!expected.isNullOrEmpty() && hash.lowercase() != expected) {
                    throw GDPSInstaller.InstallException("The launcher update is damaged (checksum mismatch).")
                }
                busyText = "Installing update…"
                progress = null
                LauncherUpdater.installPackage(context.applicationContext, file)
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                e.printStackTrace()
                errorMessage = "Launcher update failed: ${e.message ?: e.javaClass.simpleName}"
            } finally {
                busyText = null
                progress = null
            }
        }
        return true
    }
}
