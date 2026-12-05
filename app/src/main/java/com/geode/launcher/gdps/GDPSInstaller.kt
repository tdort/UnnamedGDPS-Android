package com.geode.launcher.gdps

import android.content.Context
import android.os.Build
import com.geode.launcher.utils.Constants
import com.geode.launcher.utils.DownloadUtils
import com.geode.launcher.utils.LaunchUtils
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import java.io.File
import java.io.IOException
import java.net.URI
import java.util.zip.ZipFile

/**
 * Downloads a Geometry Dash build from the manifest and gets it ready to run inside the launcher.
 * Nothing is installed on the system: the APK is kept in app storage, its assets are read
 * straight from it, and its native libraries are extracted next to it.
 *
 * "url" may point to a normal .apk, or to an .apks/.xapk/.zip bundle of split APKs
 * (a base APK plus a config.<abi> split), as exported by most APK backup tools.
 */
object GDPSInstaller {
    class InstallException(message: String) : IOException(message)

    val httpClient: OkHttpClient by lazy { OkHttpClient.Builder().build() }

    /** Turns "files/x.apk" into a full URL next to manifest.json. */
    fun resolveUrl(url: String): String = URI(GDPSConfig.MANIFEST_URL).resolve(url.trim()).toString()

    suspend fun install(
        context: Context,
        game: GDPSGame,
        build: GDPSBuild,
        pinned: Boolean,
        onStatus: (String) -> Unit,
        onProgress: (Float?) -> Unit,
    ): GDPSInstalled = withContext(Dispatchers.IO) {
        val download = File(GDPSStore.downloadsDir, "${GDPSStore.safeId(game.id)}.download")
        download.delete()

        try {
            onStatus("Downloading ${game.name} ${build.version}…")
            onProgress(0f)
            val hash = DownloadUtils.downloadFile(httpClient, resolveUrl(build.url), download) { done, total ->
                val size = if (total > 0) total else (build.size ?: 0L)
                onProgress(if (size > 0) (done.toFloat() / size).coerceIn(0f, 1f) else null)
            }

            val expected = build.sha256?.trim()?.lowercase()
            if (!expected.isNullOrEmpty() && hash.lowercase() != expected) {
                throw InstallException("The download is damaged (checksum mismatch). Please try again.")
            }

            onStatus("Installing…")
            onProgress(null)

            val gameDir = GDPSStore.gameDir(game.id)
            val staging = File(GDPSStore.gamesRoot, ".${GDPSStore.safeId(game.id)}.new")
            staging.deleteRecursively()
            staging.mkdirs()

            prepare(download, staging)

            val versionCode = readVersionCode(context, File(staging, "game.apk"))

            // swap in the new files only once everything worked
            gameDir.deleteRecursively()
            if (!staging.renameTo(gameDir)) {
                throw InstallException("Couldn't move the game into place.")
            }

            val entry = GDPSInstalled(game.id, build.version, versionCode, pinned)
            val all = GDPSStore.loadInstalled().toMutableMap()
            all[game.id] = entry
            GDPSStore.saveInstalled(all)
            entry
        } finally {
            download.delete()
        }
    }

    fun uninstall(gameId: String) {
        GDPSStore.gameDir(gameId).deleteRecursively()
        val all = GDPSStore.loadInstalled().toMutableMap()
        all.remove(gameId)
        GDPSStore.saveInstalled(all)
    }

    /** Puts game.apk and lib/ into [target]. */
    private fun prepare(download: File, target: File) {
        val apkOut = File(target, "game.apk")
        val libDir = File(target, "lib").apply { mkdirs() }

        val apks = mutableListOf<File>()
        ZipFile(download).use { zip ->
            if (zip.getEntry("AndroidManifest.xml") != null) {
                // a normal APK
                download.copyTo(apkOut, overwrite = true)
                apks += apkOut
            } else {
                // a bundle of split APKs
                val inner = zip.entries().asSequence()
                    .filter { !it.isDirectory && it.name.endsWith(".apk", ignoreCase = true) }
                    .toList()
                if (inner.isEmpty()) {
                    throw InstallException("This file isn't an Android app (no APK inside).")
                }

                val base = inner.firstOrNull { it.name.substringAfterLast('/').equals("base.apk", true) }
                    ?: inner.firstOrNull { it.name.contains(Constants.PACKAGE_NAME) && !it.name.contains("config.") }
                    ?: inner.filter { !it.name.contains("config.") }.maxByOrNull { it.size }
                    ?: throw InstallException("Couldn't find the main APK in the bundle.")

                zip.getInputStream(base).use { input -> apkOut.outputStream().use { input.copyTo(it) } }
                apks += apkOut

                // keep the ABI split around just long enough to pull libraries from it
                inner.filter { it != base && it.name.contains("config.") }.forEachIndexed { i, entry ->
                    val split = File(target, "split$i.apk")
                    zip.getInputStream(entry).use { input -> split.outputStream().use { input.copyTo(it) } }
                    apks += split
                }
            }
        }

        extractLibraries(apks, libDir)

        apks.filter { it != apkOut }.forEach { it.delete() }
    }

    private fun extractLibraries(apks: List<File>, libDir: File) {
        val abi = LaunchUtils.applicationArchitecture
        val cocos = "lib${Constants.COCOS_LIB_NAME}.so"
        val foundAbis = mutableSetOf<String>()
        var extracted = 0

        for (apk in apks) {
            ZipFile(apk).use { zip ->
                for (entry in zip.entries()) {
                    val parts = entry.name.split('/')
                    if (parts.size != 3 || parts[0] != "lib" || !parts[2].endsWith(".so")) continue
                    foundAbis += parts[1]
                    if (parts[1] != abi) continue

                    val out = File(libDir, parts[2])
                    zip.getInputStream(entry).use { input -> out.outputStream().use { input.copyTo(it) } }
                    // Android 17+ refuses to load libraries the app could still write to
                    out.setWritable(false)
                    extracted++
                }
            }
        }

        if (!File(libDir, cocos).exists()) {
            val others = foundAbis.joinToString()
            throw InstallException(
                if (extracted == 0 && others.isNotEmpty())
                    "This build doesn't support your device ($abi). It only contains: $others."
                else
                    "This build is missing the game library ($cocos)."
            )
        }
    }

    private fun readVersionCode(context: Context, apk: File): Long {
        @Suppress("DEPRECATION")
        val info = context.packageManager.getPackageArchiveInfo(apk.path, 0)
            ?: throw InstallException("The downloaded game couldn't be read.")

        if (info.packageName != Constants.PACKAGE_NAME) {
            // still allowed (a renamed client works the same), just worth logging
            println("GDPS: installed package is ${info.packageName}")
        }

        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) info.longVersionCode
        else @Suppress("DEPRECATION") info.versionCode.toLong()
    }

    /** True if the device can run this build at all (checked before downloading where possible). */
    fun isInstalledOk(context: Context, installed: GDPSInstalled): Boolean =
        installed.apkFile().exists() && File(installed.libDir(), "lib${Constants.COCOS_LIB_NAME}.so").exists() &&
            runCatching {
                @Suppress("DEPRECATION")
                context.packageManager.getPackageArchiveInfo(installed.apkFile().path, 0) != null
            }.getOrDefault(false)
}
