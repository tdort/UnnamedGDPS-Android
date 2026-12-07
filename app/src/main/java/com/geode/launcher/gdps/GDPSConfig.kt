package com.geode.launcher.gdps

import androidx.compose.ui.graphics.Color

/**
 * Everything you need to brand the launcher lives in this file.
 */
object GDPSConfig {
    /** Shown at the top of the launcher. */
    const val NAME = "Unnamed GDPS"

    /**
     * The same manifest.json the Windows and iOS launchers use.
     * Android builds go in each game's "android" list, launcher updates in "androidLauncher".
     */
    const val MANIFEST_URL = "https://unnamedgdps.cc.cd/launcher/manifest.json"
    /** Says whether this device's IP address is banned ("ban=ip", see incl/unnamed/banStatus.php on the server). */
    const val BAN_STATUS_URL = "https://unnamedgdps.cc.cd/unnamedBanStatus.php"

    /** Optional links (null hides the button). */
    val DISCORD_URL: String? = null
    val WEBSITE_URL: String? = "https://unnamedgdps.cc.cd"

    /** Upstream Geode extras (bundled mods, in-game update notices) stay off; Geode itself is handled by GDPSGeode. */
    const val GEODE_ENABLED = false
}

/** Colours copied from the Windows launcher so all launchers look the same. */
object GDPSTheme {
    val bg = Color(0xFF0F1117)
    val panel = Color(0xFF171A23)
    val card = Color(0xFF1F2330)
    val border = Color(0xFF2B3040)
    val text = Color(0xFFECEEF4)
    val muted = Color(0xFF8A90A3)
    val soft = Color(0xFFC9CDD8)
    val accent = Color(0xFF4CD964)
    val accentText = Color(0xFF0B1A0F)
    val warn = Color(0xFFFFC83D)
    val warnBg = Color(0xFF2A2410)
    val danger = Color(0xFFFF5C6C)
    val dangerBg = Color(0xFF2A1216)
    val event = Color(0xFFB78CFF)

    /** Parses "#RRGGBB" from the manifest; null if it isn't a valid colour. */
    fun fromHex(hex: String?): Color? {
        val s = hex?.trim()?.removePrefix("#") ?: return null
        if (s.length != 6) return null
        val v = s.toLongOrNull(16) ?: return null
        return Color(0xFF000000 or v)
    }
}
