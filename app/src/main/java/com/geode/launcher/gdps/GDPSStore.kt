package com.geode.launcher.gdps

import android.app.Application
import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit
import java.io.File

/** Holds the application context so code without a Context (like GamePackageUtils) can reach the store. */
class GDPSApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        GDPSStore.init(this)
    }
}

/**
 * What's installed and what the player picked. Each GD version lives in its own folder:
 *   files/games/<id>/game.apk   the downloaded game (assets are read straight from it)
 *   files/games/<id>/lib/       its native libraries for this device (read-only)
 */
object GDPSStore {
    private const val PREFS = "GDPSLauncher"
    private const val KEY_INSTALLED = "installed"
    private const val KEY_SELECTED = "selectedGame"
    private const val KEY_DISMISSED = "dismissedAnnouncements"
    private const val KEY_GEODE = "geodeEnabled"

    private lateinit var appContext: Context

    fun init(context: Context) {
        if (!::appContext.isInitialized) {
            appContext = context.applicationContext
        }
    }

    private val prefs: SharedPreferences
        get() = appContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    val gamesRoot: File get() = File(appContext.filesDir, "games")

    val manifestCache: File get() = File(appContext.filesDir, "gdps-manifest.json")

    val downloadsDir: File get() = File(appContext.cacheDir, "downloads").apply { mkdirs() }

    /** Folder-safe version of a manifest id ("2.2" stays "2.2", odd characters become "_"). */
    fun safeId(id: String) = id.replace(Regex("[^A-Za-z0-9._-]"), "_")

    fun gameDir(id: String) = File(gamesRoot, safeId(id))

    fun loadInstalled(): Map<String, GDPSInstalled> {
        val raw = prefs.getString(KEY_INSTALLED, null) ?: return emptyMap()
        val all = runCatching { gdpsJson.decodeFromString<Map<String, GDPSInstalled>>(raw) }.getOrNull()
            ?: return emptyMap()
        // forget versions whose files are gone
        return all.filterValues { it.apkFile().exists() }
    }

    fun saveInstalled(installed: Map<String, GDPSInstalled>) {
        prefs.edit { putString(KEY_INSTALLED, gdpsJson.encodeToString(installed)) }
    }

    /** The GD version PLAY starts. Also decides which save folder the game uses. */
    var selectedGameId: String?
        get() = if (::appContext.isInitialized) prefs.getString(KEY_SELECTED, null) else null
        set(value) = prefs.edit { putString(KEY_SELECTED, value) }

    fun selectedInstall(): GDPSInstalled? {
        val id = selectedGameId ?: return null
        return loadInstalled()[id]
    }

    var dismissedAnnouncements: Set<String>
        get() = prefs.getStringSet(KEY_DISMISSED, emptySet()) ?: emptySet()
        set(value) = prefs.edit { putStringSet(KEY_DISMISSED, value) }

    /** Game ids that start with Geode. */
    var geodeEnabled: Set<String>
        get() = if (::appContext.isInitialized) prefs.getStringSet(KEY_GEODE, emptySet()) ?: emptySet() else emptySet()
        set(value) = prefs.edit { putStringSet(KEY_GEODE, value.toSet()) }
}
