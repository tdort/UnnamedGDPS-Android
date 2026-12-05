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
 * Mods and Geode's own data go into the game's save folder like on PC.
 */
object GDPSGeode {
    private fun dir(gameId: String) = File(GDPSStore.gameDir(gameId), "geode")
    private fun library(gameId: String) = File(dir(gameId), "Geode.so")
    private fun versionFile(gameId: String) = File(dir(gameId), "version")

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
        return installedVersion(game.id) != release.version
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
            target.deleteRecursively()
            target.mkdirs()
            val lib = library(game.id)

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
