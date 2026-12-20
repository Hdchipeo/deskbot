package store.chotdiy.nemo

import android.app.Notification
import android.os.Bundle
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import java.util.concurrent.ConcurrentHashMap

/**
 * Captures whitelisted phone notifications on Android, applies OTP privacy filtering
 * and per-app rate limiting (1.5s), and forwards payloads to Flutter via NemoBridgeChannel.
 */
class NemoNotificationService : NotificationListenerService() {

    companion object {
        private const val RATE_LIMIT_MS = 1500L

        private val PACKAGE_MAP = mapOf(
            "com.facebook.katana" to "facebook",
            "com.facebook.lite" to "facebook",
            "com.facebook.orca" to "messenger",
            "com.facebook.mlite" to "messenger",
            "com.zing.zalo" to "zalo",
            "org.telegram.messenger" to "telegram",
            "com.instagram.android" to "instagram",
            "com.zhiliaoapp.musically" to "tiktok",
            "com.ss.android.ugc.trill" to "tiktok",
            "com.google.android.gm" to "gmail",
            "com.google.android.apps.messaging" to "sms",
            "com.android.mms" to "sms",
            "com.google.android.dialer" to "phone",
            "com.android.incallui" to "phone",
            "com.google.android.calendar" to "calendar",
            "com.samsung.android.messaging" to "sms",
            "com.spotify.music" to "spotify",
            "com.soundcloud.android" to "soundcloud",
            "com.google.android.apps.youtube.music" to "youtube_music",
            "com.google.android.youtube" to "youtube",
            "com.shopee.vn" to "shopee",
            "com.lazada.android" to "lazada",
            "com.microsoft.office.outlook" to "outlook",
            "bbl.intl.bambulab.com" to "bambu_handy",
            "com.github.android" to "github",
            "com.google.android.apps.bard" to "gemini",
            "com.openai.chatgpt" to "chatgpt",
            "com.grabtaxi.passenger" to "grab",
            "vn.com.techcombank.bb.app" to "techcombank",
            "com.microsoft.teams" to "teams",
            "com.mservice.momotransfer" to "momo"
        )

        private val OTP_REGEX = Regex(
            "(?i)\\b(otp|mã xác thực|ma xac thuc|verification code|security code|passcode|pin code)\\b"
        )

        @Volatile
        var onNotificationCaptured: ((Map<String, Any>) -> Unit)? = null

        @Volatile
        var allowedAppIds: Set<String> = setOf(
            "facebook", "messenger", "zalo", "telegram", "instagram", "tiktok",
            "gmail", "sms", "phone", "calendar"
        )

        @Volatile
        var hideOtpContent: Boolean = true
    }

    private val lastSentByApp = ConcurrentHashMap<String, Long>()

    override fun onNotificationPosted(sbn: StatusBarNotification?) {
        if (sbn == null) return
        val pkg = sbn.packageName ?: return
        val appId = PACKAGE_MAP[pkg] ?: return
        if (!allowedAppIds.contains(appId)) return

        val notification = sbn.notification ?: return
        if ((notification.flags and Notification.FLAG_GROUP_SUMMARY) != 0) return

        val now = System.currentTimeMillis()
        val prev = lastSentByApp[appId] ?: 0L
        if (now - prev < RATE_LIMIT_MS) return
        lastSentByApp[appId] = now

        val extras: Bundle = notification.extras ?: Bundle.EMPTY
        val sender = extras.getCharSequence(Notification.EXTRA_TITLE)?.toString()?.trim().orEmpty()
        var body = extras.getCharSequence(Notification.EXTRA_TEXT)?.toString()?.trim().orEmpty()
        if (sender.isEmpty() && body.isEmpty()) return

        if (hideOtpContent && (OTP_REGEX.containsMatchIn(body) || OTP_REGEX.containsMatchIn(sender))) {
            body = "Nội dung bảo mật (đã ẩn mã OTP)"
        }

        onNotificationCaptured?.invoke(
            mapOf(
                "app_id" to appId,
                "sender" to sender.take(47),
                "body" to body.take(159),
                "ts_ms" to now
            )
        )
    }
}
