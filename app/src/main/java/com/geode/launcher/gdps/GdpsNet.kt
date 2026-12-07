package com.geode.launcher.gdps

import androidx.annotation.Keep
import java.net.HttpURLConnection
import java.net.URL

/**
 * Small web requests for the game additions (cpp/mobile), which have no HTTP of their own.
 * Called from native code on a background thread.
 */
@Keep
object GdpsNet {
    @Keep
    @JvmStatic
    fun get(url: String): String? = try {
        val connection = URL(url).openConnection() as HttpURLConnection
        connection.connectTimeout = 8000
        connection.readTimeout = 8000
        connection.useCaches = false
        try {
            if (connection.responseCode in 200..299) {
                connection.inputStream.bufferedReader().use { it.readText() }
            } else {
                null
            }
        } finally {
            connection.disconnect()
        }
    } catch (e: Exception) {
        null
    }
}
