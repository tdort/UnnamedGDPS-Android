package com.geode.launcher.gdps

import kotlinx.serialization.Serializable
import kotlinx.serialization.SerialName
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.decodeFromJsonElement
import java.security.MessageDigest
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

val gdpsJson = Json {
    ignoreUnknownKeys = true
    isLenient = true
    coerceInputValues = true
    explicitNulls = false
}

/** The manifest.json format, shared with the Windows and iOS launchers. */
data class GDPSManifest(
    val news: String?,
    val androidLauncher: GDPSLauncherRelease?,
    val announcements: List<GDPSAnnouncement>,
    val games: List<GDPSGame>,
) {
    /** Only GD versions that have at least one Android build are shown. */
    val androidGames: List<GDPSGame> get() = games.filter { it.builds.isNotEmpty() }

    companion object {
        fun parse(text: String): GDPSManifest {
            val root = gdpsJson.parseToJsonElement(text) as? JsonObject
                ?: throw IllegalArgumentException("manifest.json is not a JSON object")

            fun <T> list(key: String, decode: (JsonElement) -> T): List<T> =
                // one broken entry shouldn't break the whole manifest
                (root[key] as? JsonArray)?.mapNotNull { runCatching { decode(it) }.getOrNull() } ?: emptyList()

            return GDPSManifest(
                news = runCatching { gdpsJson.decodeFromJsonElement<String>(root["news"]!!) }.getOrNull(),
                androidLauncher = root["androidLauncher"]?.let {
                    runCatching { gdpsJson.decodeFromJsonElement<GDPSLauncherRelease>(it) }.getOrNull()
                },
                announcements = list("announcements") { gdpsJson.decodeFromJsonElement<GDPSAnnouncement>(it) },
                games = list("games") { gdpsJson.decodeFromJsonElement<GDPSGame>(it) },
            )
        }
    }
}

/**
 * One entry of "announcements". Only "message" is required:
 *   {
 *     "id": "event-dec",                  // optional; used to remember dismissals
 *     "title": "Christmas event",         // optional
 *     "message": "Double stars all week!",
 *     "style": "event",                   // optional: "info" (default), "event", "warning"
 *     "link": "https://discord.gg/...",   // optional: shows a button
 *     "linkText": "Join Discord",         // optional, default "Open"
 *     "dismissible": true,                // optional, default true
 *     "until": "2026-12-31"               // optional: hidden after this date
 *   }
 */
@Serializable
data class GDPSAnnouncement(
    @SerialName("id") val rawId: String? = null,
    val title: String? = null,
    val message: String,
    val style: String? = null,
    val link: String? = null,
    val linkText: String? = null,
    val dismissible: Boolean? = null,
    val until: String? = null,
) {
    /** Stable id: the given one, or one derived from the text (so editing the text shows it again). */
    val id: String
        get() {
            if (!rawId.isNullOrEmpty()) return rawId
            val digest = MessageDigest.getInstance("SHA-256").digest("${title ?: ""}|$message".toByteArray())
            return digest.take(8).joinToString("") { "%02x".format(it) }
        }

    val linkUrl: String? get() = link?.takeIf { it.isNotBlank() }

    val isExpired: Boolean
        get() {
            val u = until?.takeIf { it.isNotBlank() } ?: return false
            val end = runCatching {
                SimpleDateFormat("yyyy-MM-dd", Locale.US).parse(u.take(10))
            }.getOrNull() ?: return false
            // visible through the whole "until" day
            return Date().time >= end.time + 24L * 60 * 60 * 1000
        }
}

/**
 * "androidLauncher": tells players a newer version of this app exists.
 *   "apk"  → downloaded and installed from inside the launcher
 *   "url"  → a download page, opened in the browser if there's no "apk"
 */
@Serializable
data class GDPSLauncherRelease(
    val version: String,
    val apk: String? = null,
    val url: String? = null,
    val sha256: String? = null,
    val notes: String? = null,
    /** Start the update as soon as the launcher opens. */
    val mandatory: Boolean? = null,
)

@Serializable
data class GDPSGame(
    val id: String,
    val name: String,
    val description: String? = null,
    val image: String? = null,
    val color: String? = null,
    /** Android builds of your client for this GD version, newest first. Each "url" points to an .apk. */
    val android: List<GDPSBuild>? = null,
    /** Geode for this GD version; the launcher shows a Geode checkbox when it's set. */
    val androidGeode: GDPSGeodeRelease? = null,
) {
    val builds: List<GDPSBuild> get() = android ?: emptyList()
    val latest: GDPSBuild? get() = builds.firstOrNull()
    val badge: String get() = id.take(4)
}

@Serializable
data class GDPSBuild(
    val version: String,
    val date: String? = null,
    val url: String,
    val sha256: String? = null,
    val size: Long? = null,
    val notes: String? = null,
) {
    val label: String get() = if (date != null) "$version  ·  $date" else version
}

/** One installed GD version. */
@Serializable
data class GDPSInstalled(
    val gameId: String,
    val version: String,
    /** GD's own version code from the APK, e.g. 43 for 2.2091. */
    val versionCode: Long = 0,
    /** True if the player picked an older build on purpose; then we don't nag them to update. */
    val pinned: Boolean = false,
) {
    fun dir() = GDPSStore.gameDir(gameId)
    fun apkFile() = java.io.File(dir(), "game.apk")
    fun libDir() = java.io.File(dir(), "lib")
}

/** Compares "1.2.10" > "1.2.9" properly. */
fun gdpsVersionIsNewer(a: String, than: String): Boolean {
    fun parts(v: String) = v.split('.').map { p -> p.filter { it.isDigit() }.toIntOrNull() ?: 0 }
    val pa = parts(a)
    val pb = parts(than)
    for (i in 0 until maxOf(pa.size, pb.size)) {
        val x = pa.getOrElse(i) { 0 }
        val y = pb.getOrElse(i) { 0 }
        if (x != y) return x > y
    }
    return false
}

/**
 * "androidGeode" on a game:
 *   {
 *     "version": "v6.1.0",
 *     "gd": "2.2091",
 *     "android64": { "url": "files/geode-v6.1.0-android64.zip", "sha256": "…" },
 *     "android32": { "url": "files/geode-v6.1.0-android32.zip", "sha256": "…" },
 *     "mod": { "version": "v1.0.0", "url": "files/unnamedgdps.core-v1.0.0.geode", "sha256": "…" }
 *   }
 * "mod" is our own Geode mod (the server's additions); it's always installed and turned on with Geode.
 * Each url may be the .zip from Geode's releases or the .so itself.
 * Changing "version" makes every player re-download it (that's the auto update).
 */
@Serializable
data class GDPSGeodeRelease(
    val version: String,
    val gd: String? = null,
    val android64: GDPSGeodeFile? = null,
    val android32: GDPSGeodeFile? = null,
    val mod: GDPSGeodeMod? = null,
) {
    fun forPlatform(platform: String): GDPSGeodeFile? = when (platform) {
        "android64" -> android64
        "android32" -> android32
        else -> null
    }
}

@Serializable
data class GDPSGeodeMod(
    val version: String,
    val url: String,
    val sha256: String? = null,
    val size: Long? = null,
)

@Serializable
data class GDPSGeodeFile(
    val url: String,
    val sha256: String? = null,
    val size: Long? = null,
)
