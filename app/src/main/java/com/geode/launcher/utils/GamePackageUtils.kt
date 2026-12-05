package com.geode.launcher.utils

import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.content.pm.PackageManager
import android.content.res.AssetManager
import android.os.Build
import android.util.Log
import com.geode.launcher.gdps.GDPSStore
import okio.ByteString.Companion.toByteString

object GamePackageUtils {
    /**
     * The game is not installed on the system. The launcher downloads Geometry Dash APKs
     * (one per GD version, see GDPSStore) and this returns the one that's currently selected,
     * with its paths filled in so the rest of the launcher can treat it like an installed app.
     */
    fun getGamePackageInfo(packageManager: PackageManager): PackageInfo {
        val game = GDPSStore.selectedInstall()
            ?: throw PackageManager.NameNotFoundException(Constants.PACKAGE_NAME)

        val apk = game.apkFile()
        if (!apk.exists()) {
            throw PackageManager.NameNotFoundException(Constants.PACKAGE_NAME)
        }

        val cached = cachedInfo
        if (cached != null && cachedPath == apk.path && cachedModified == apk.lastModified()) {
            return cached
        }

        @Suppress("DEPRECATION")
        val info = packageManager.getPackageArchiveInfo(apk.path, 0)
            ?: throw PackageManager.NameNotFoundException(Constants.PACKAGE_NAME)

        val appInfo = info.applicationInfo ?: ApplicationInfo().also { info.applicationInfo = it }
        appInfo.sourceDir = apk.path
        appInfo.publicSourceDir = apk.path
        appInfo.splitSourceDirs = null
        appInfo.nativeLibraryDir = game.libDir().path
        appInfo.flags = appInfo.flags or ApplicationInfo.FLAG_EXTRACT_NATIVE_LIBS

        cachedInfo = info
        cachedPath = apk.path
        cachedModified = apk.lastModified()

        return info
    }

    private var cachedInfo: PackageInfo? = null
    private var cachedPath: String? = null
    private var cachedModified: Long = 0L

    fun isGameInstalled(packageManager: PackageManager): Boolean {
        return try {
            getGamePackageInfo(packageManager)
            true
        } catch (e: PackageManager.NameNotFoundException) {
            false
        }
    }

    fun showDownloadBadge(packageManager: PackageManager) = !isGameInstalled(packageManager)

    fun getGameVersionCode(packageManager: PackageManager): Long {
        val game = getGamePackageInfo(packageManager)

        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            game.longVersionCode
        } else {
            @Suppress("DEPRECATION")
            game.versionCode.toLong()
        }
    }

    fun getGameVersionCodeOrNull(packageManager: PackageManager): Long? {
        return try {
            getGameVersionCode(packageManager)
        } catch (e: PackageManager.NameNotFoundException) {
            null
        }
    }

    fun getGameVersionString(packageManager: PackageManager): String {
        return try {
            val game = getGamePackageInfo(packageManager)
            return game.versionName ?: "0.000"
        } catch (_: PackageManager.NameNotFoundException) {
            "0.000"
        }
    }

    private val gameVersionMap = mapOf(
        37L to "2.200",
        38L to "2.205",
        39L to "2.206",
        40L to "2.2074", // ok
        41L to "2.2081",
        42L to "2.209",
        43L to "2.2091",
    )

    /**
     * Gets the version name that more closely aligns to the Windows/macOS releases
     */
    fun getUnifiedVersionName(packageManager: PackageManager): String {
        val versionCode = getGameVersionCode(packageManager)
        return gameVersionMap[versionCode] ?: getGameVersionString(packageManager)
    }

    fun getSupportedUnifiedVersion(): String {
        return gameVersionMap[Constants.SUPPORTED_VERSION_CODE] ?: Constants.SUPPORTED_VERSION_STRING
    }

    fun detectAbiMismatch(context: Context, packageInfo: PackageInfo, loadException: Error): Boolean {
        val abi = LaunchUtils.applicationArchitecture
        val isExtracted =
            packageInfo.applicationInfo!!.flags and ApplicationInfo.FLAG_EXTRACT_NATIVE_LIBS == ApplicationInfo.FLAG_EXTRACT_NATIVE_LIBS
        val isSplit = (packageInfo.applicationInfo?.splitSourceDirs?.size ?: 0) > 1

        val versionCode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            packageInfo.longVersionCode
        } else {
            @Suppress("DEPRECATION")
            packageInfo.versionCode.toLong()
        }

        val metadata =
            "Geometry Dash metadata:\nSplit sources: $isSplit\nExtracted libraries: $isExtracted\nLauncher architecture: $abi\nGame version: $versionCode"
        Log.i("GeodeLauncher", metadata)

        // easiest check! these messages are hardcoded in bionic/linker/linker_phdr.cpp
        if (loadException.message?.contains("32-bit instead of 64-bit") == true) {
            return true
        }

        if (loadException.message?.contains("64-bit instead of 32-bit") == true) {
            return true
        }

        // determine if it can find gd libraries for the opposite architecture
        val gdBinaryName = "lib${Constants.COCOS_LIB_NAME}.so"
        val oppositeArchitecture = if (abi == "arm64-v8a") "armeabi-v7a" else "arm64-v8a"

        // detect issues using native library directory (only works on extracted libraries)
        val nativeLibraryDir = packageInfo.applicationInfo!!.nativeLibraryDir

        if (nativeLibraryDir.contains(oppositeArchitecture)) {
            return true
        }

        // android has some odd behavior where 32bit libraries get installed to the arm directory instead of armeabi-v7a
        // detect it, ig
        if (oppositeArchitecture == "armeabi-v7a" && nativeLibraryDir.contains("/lib/arm/")) {
            return true
        }

        if (!isExtracted) {
            try {
                context.assets.openNonAssetFd("lib/$oppositeArchitecture/$gdBinaryName")
                return true
            } catch (_: Exception) {
                // this is good, actually!
            }
        }

        return false
    }

    @SuppressLint("DiscouragedPrivateApi")
    fun addAssetsFromPackage(assetManager: AssetManager, packageInfo: PackageInfo) {
        // this method is officially marked as deprecated but it is the only method we are allowed to reflect
        // (the source recommends replacing with AssetManager.setApkAssets(ApkAssets[], boolean) lol)
        val clazz = assetManager.javaClass
        val aspMethod = clazz.getDeclaredMethod("addAssetPath", String::class.java)

        aspMethod.invoke(assetManager, packageInfo.applicationInfo?.sourceDir)
        packageInfo.applicationInfo?.splitSourceDirs?.forEach {
            aspMethod.invoke(assetManager, it)
        }
    }

    private const val GAME_CERTIFICATE_HASH = "f5e7d8284d72c461a5f022d0cf755df101c3bb1e69cbe241bc1aef2cc5610a43"
    private const val AMAZON_CERTIFICATE_HASH = "1f228081e4d66e006887d4ba0f3d40e96a80c758b84231f11cd5c1c9aef6048f"

    private fun validateCertificate(certificate: ByteArray): GameSource = when (val hash = certificate.toByteString().sha256().hex()) {
        GAME_CERTIFICATE_HASH -> GameSource.GOOGLE
        AMAZON_CERTIFICATE_HASH -> GameSource.AMAZON
        else -> {
            println("Encountered certificate hash: $hash")
            GameSource.UNKNOWN
        }
    }

    enum class GameSource {
        UNKNOWN, GOOGLE, AMAZON
    }

    @Suppress("UNUSED_PARAMETER")
    fun identifyGameSource(packageManager: PackageManager): GameSource = GameSource.UNKNOWN

    // builds come from the server, not from a store
    @Suppress("UNUSED_PARAMETER")
    fun identifyGameLegitimacy(packageManager: PackageManager) = true
}
