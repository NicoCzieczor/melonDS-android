package me.magnum.melonds.github.repositories

import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit
import androidx.core.net.toUri
import me.magnum.melonds.common.suspendMapCatching
import me.magnum.melonds.common.suspendRunCatching
import me.magnum.melonds.domain.model.Version
import me.magnum.melonds.domain.model.appupdate.AppUpdate
import me.magnum.melonds.domain.repositories.UpdatesRepository
import me.magnum.melonds.github.GitHubApi
import me.magnum.melonds.github.PREF_KEY_GITHUB_CHECK_FOR_UPDATES
import me.magnum.melonds.github.dtos.ReleaseDto
import me.magnum.melonds.utils.PackageManagerCompat
import java.util.Calendar
import java.util.concurrent.TimeUnit
import kotlin.time.Instant

class GitHubProdUpdatesRepository(private val context: Context, private val api: GitHubApi, private val preferences: SharedPreferences) : UpdatesRepository {
    companion object {
        private const val APK_CONTENT_TYPE = "application/vnd.android.package-archive"
        private const val KEY_SKIP_VERSION = "github_updates_skip_version"
        private const val KEY_LAST_UPDATE_CHECK = "github_updates_last_check"

        // PokéHub: bei jedem App-Start prüfen (Upstream: alle 22 h) – höchstens alle 5 min, falls die Startseite
        // mehrfach neu entsteht. GitHub erlaubt ohne Anmeldung 60 Abfragen pro Stunde.
        private const val UPDATE_CHECK_DELAY_MINUTES = 5
    }

    override suspend fun checkNewUpdate(): Result<AppUpdate?> {
        if (!shouldCheckUpdates()) {
            return Result.success(null)
        }

        return suspendRunCatching {
            api.getLatestRelease()
        }.suspendMapCatching { release ->
            updateLastUpdateCheckTime()

            if (isReleaseNewUpdate(release) && !shouldSkipUpdate(release)) {
                val apkBinary = release.assets.firstOrNull { it.contentType == APK_CONTENT_TYPE }
                if (apkBinary != null) {
                    AppUpdate(
                        AppUpdate.Type.PRODUCTION,
                        apkBinary.id,
                        apkBinary.url.toUri(),
                        Version.fromString(release.tagName),
                        release.body,
                        apkBinary.size,
                        Instant.parse(release.createdAt),
                    )
                } else {
                    null
                }
            } else {
                 null
            }
        }
    }

    override fun skipUpdate(update: AppUpdate) {
        preferences.edit {
            putString(KEY_SKIP_VERSION, update.newVersion.toString())
        }
    }

    override fun notifyUpdateDownloaded(update: AppUpdate) {
        // Do nothing
    }

    private fun shouldCheckUpdates(): Boolean {
        val updateCheckEnabled = preferences.getBoolean(PREF_KEY_GITHUB_CHECK_FOR_UPDATES, true)
        if (!updateCheckEnabled) {
            // PokéHub: Upstream gab hier true zurück → Schalter „Check for updates“ aus prüfte trotzdem
            return false
        }

        val lastCheckUpdateTimestamp = preferences.getLong(KEY_LAST_UPDATE_CHECK, -1)
        if (lastCheckUpdateTimestamp == (-1).toLong()) {
            return true
        }

        val currentDate = Calendar.getInstance().time

        val difference = currentDate.time - lastCheckUpdateTimestamp
        val minutesDifference = TimeUnit.MINUTES.convert(difference, TimeUnit.MILLISECONDS)

        return minutesDifference >= UPDATE_CHECK_DELAY_MINUTES
    }

    private fun updateLastUpdateCheckTime() {
        val currentDate = Calendar.getInstance().time
        preferences.edit {
            putLong(KEY_LAST_UPDATE_CHECK, currentDate.time)
        }
    }

    private fun shouldSkipUpdate(releaseDto: ReleaseDto): Boolean {
        val skipVersionString = preferences.getString(KEY_SKIP_VERSION, null) ?: return false

        val releaseVersion = Version.fromString(releaseDto.tagName)
        val skipVersion = Version.fromString(skipVersionString)

        return skipVersion >= releaseVersion
    }

    private fun isReleaseNewUpdate(releaseDto: ReleaseDto): Boolean {
        val packageInfo = PackageManagerCompat.getPackageInfo(context.packageManager, context.packageName, 0)

        // PokéHub: versionName ist z. B. „0.6.1 (abc1234) GH“ – siehe Version.fromAppVersionName
        val currentVersion = Version.fromAppVersionName(packageInfo.versionName!!)
        val releaseVersion = Version.fromString(releaseDto.tagName)

        return releaseVersion > currentVersion
    }
}