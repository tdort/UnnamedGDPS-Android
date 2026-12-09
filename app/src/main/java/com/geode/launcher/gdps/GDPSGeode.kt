package com.geode.launcher.gdps

import com.geode.launcher.utils.DownloadUtils
import com.geode.launcher.utils.LaunchUtils
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.util.zip.ZipFile

/**
 * Geode for each GD version, downloaded from the server (see "androidGeode" in manifest.json).
 * Stored next to the game:
 *   files/games/<id>/geode/Geode.so    the loader (read-only)
 *   files/games/<id>/geode/version     which "version" from the manifest it is
 *   files/games/<id>/geode/unnamedgdps.core.geode (+ mod-version)  our Geode mod ("mod" in the manifest)
 * Mods and Geode's own data go into the game's save folder like on PC. Our mod is copied into
 * Geode's mods folder and turned on every time the game starts with Geode (installMod).
 */
object GDPSGeode {
    private fun dir(gameId: String) = File(GDPSStore.gameDir(gameId), "geode")
    private fun library(gameId: String) = File(dir(gameId), "Geode.so")
    private fun versionFile(gameId: String) = File(dir(gameId), "version")
    private const val MOD_ID = "unnamedgdps.core"
    private fun modFile(gameId: String) = File(dir(gameId), "$MOD_ID.geode")
    private fun modVersionFile(gameId: String) = File(dir(gameId), "mod-version")

    fun installedModVersion(gameId: String): String? =
        modVersionFile(gameId).takeIf { it.exists() && modFile(gameId).exists() }?.readText()?.trim()

    val platform: String get() = LaunchUtils.platformName

    fun isEnabled(gameId: String) = gameId in GDPSStore.geodeEnabled

    fun setEnabled(gameId: String, enabled: Boolean) {
        GDPSStore.geodeEnabled = if (enabled) GDPSStore.geodeEnabled + gameId else GDPSStore.geodeEnabled - gameId
    }

    fun installedVersion(gameId: String): String? =
        versionFile(gameId).takeIf { it.exists() && library(gameId).exists() }?.readText()?.trim()

    /** True if PLAY has to download Geode first (missing or the manifest has a newer one). */
    fun needsDownload(game: GDPSGame): Boolean {
        val release = game.androidGeode ?: return false
        if (release.forPlatform(platform) == null) return false
        if (installedVersion(game.id) != release.version) return true
        val mod = release.mod ?: return false
        return installedModVersion(game.id) != mod.version
    }

    /** Called by the game activity: the Geode library to load, or null to start plain GD. */
    fun enabledLibrary(): File? {
        val id = GDPSStore.selectedGameId ?: return null
        if (!isEnabled(id)) return null
        return library(id).takeIf { it.exists() }
    }

    suspend fun download(
        game: GDPSGame,
        onStatus: (String) -> Unit,
        onProgress: (Float?) -> Unit,
    ) = withContext(Dispatchers.IO) {
        val release = game.androidGeode ?: return@withContext
        if (installedVersion(game.id) != release.version) downloadLoader(game, release, onStatus, onProgress)
        release.mod?.let { mod ->
            if (installedModVersion(game.id) != mod.version) downloadMod(game, mod, onStatus, onProgress)
        }
    }

    private suspend fun downloadMod(game: GDPSGame, mod: GDPSGeodeMod, onStatus: (String) -> Unit, onProgress: (Float?) -> Unit) {
        val download = File(GDPSStore.downloadsDir, "geode-mod-${GDPSStore.safeId(game.id)}.download")
        download.delete()
        try {
            onStatus("Downloading Unnamed GDPS for Geode ${mod.version}…")
            onProgress(0f)
            val hash = DownloadUtils.downloadFile(GDPSInstaller.httpClient, GDPSInstaller.resolveUrl(mod.url), download) { done, total ->
                val size = if (total > 0) total else (mod.size ?: 0L)
                onProgress(if (size > 0) (done.toFloat() / size).coerceIn(0f, 1f) else null)
            }
            val expected = mod.sha256?.trim()?.lowercase()
            if (!expected.isNullOrEmpty() && hash.lowercase() != expected) {
                throw GDPSInstaller.InstallException("The Unnamed GDPS mod download is damaged (checksum mismatch). Please try again.")
            }
            dir(game.id).mkdirs()
            download.copyTo(modFile(game.id), overwrite = true)
            modVersionFile(game.id).writeText(mod.version)
        } finally {
            download.delete()
        }
    }

    /**
     * Called by the game activity before Geode loads: puts our mod into Geode's mods folder
     * (<base>/game/geode/mods) and makes sure it's turned on (<base>/save/geode/mods/geode.loader/saved.json).
     */
    fun installMod(baseDir: File) {
        val id = GDPSStore.selectedGameId ?: return
        val source = modFile(id).takeIf { it.exists() } ?: return
        try {
            val target = File(baseDir, "game/geode/mods/$MOD_ID.geode")
            target.parentFile?.mkdirs()
            if (!target.exists() || target.length() != source.length() || !target.readBytes().contentEquals(source.readBytes())) {
                source.copyTo(target, overwrite = true)
            }

            val saved = File(baseDir, "save/geode/mods/geode.loader/saved.json")
            if (saved.exists()) {
                val json = org.json.JSONObject(saved.readText().ifBlank { "{}" })
                if (!json.optBoolean("should-load-$MOD_ID", true)) {
                    json.put("should-load-$MOD_ID", true)
                    saved.writeText(json.toString())
                }
            }
        } catch (e: Exception) {
            android.util.Log.e("GeodeLauncher", "Couldn't install the Unnamed GDPS Geode mod", e)
        }
    }

    private suspend fun downloadLoader(game: GDPSGame, release: GDPSGeodeRelease, onStatus: (String) -> Unit, onProgress: (Float?) -> Unit) {
        val file = release.forPlatform(platform)
            ?: throw GDPSInstaller.InstallException("Geode isn't available for this device.")

        val download = File(GDPSStore.downloadsDir, "geode-${GDPSStore.safeId(game.id)}.download")
        download.delete()
        try {
            onStatus("Downloading Geode ${release.version}…")
            onProgress(0f)
            val hash = DownloadUtils.downloadFile(GDPSInstaller.httpClient, GDPSInstaller.resolveUrl(file.url), download) { done, total ->
                val size = if (total > 0) total else (file.size ?: 0L)
                onProgress(if (size > 0) (done.toFloat() / size).coerceIn(0f, 1f) else null)
            }
            val expected = file.sha256?.trim()?.lowercase()
            if (!expected.isNullOrEmpty() && hash.lowercase() != expected) {
                throw GDPSInstaller.InstallException("The Geode download is damaged (checksum mismatch). Please try again.")
            }

            onStatus("Installing Geode…")
            onProgress(null)

            val target = dir(game.id)
            target.mkdirs()
            val lib = library(game.id)
            lib.setWritable(true)
            lib.delete()

            if (isZip(download)) {
                ZipFile(download).use { zip ->
                    val entry = zip.entries().asSequence()
                        .filter { !it.isDirectory && it.name.endsWith(".so") }
                        .sortedByDescending { it.name.contains(platform) }
                        .firstOrNull()
                        ?: throw GDPSInstaller.InstallException("The Geode download doesn't contain a library.")
                    zip.getInputStream(entry).use { input -> lib.outputStream().use { input.copyTo(it) } }
                }
            } else {
                download.copyTo(lib, overwrite = true)
            }

            // Android 17+ refuses to load libraries the app could still write to
            lib.setWritable(false)
            versionFile(game.id).writeText(release.version)
        } finally {
            download.delete()
        }
    }

    private fun isZip(file: File): Boolean = file.inputStream().use {
        val head = ByteArray(2)
        it.read(head) == 2 && head[0] == 'P'.code.toByte() && head[1] == 'K'.code.toByte()
    }
}
