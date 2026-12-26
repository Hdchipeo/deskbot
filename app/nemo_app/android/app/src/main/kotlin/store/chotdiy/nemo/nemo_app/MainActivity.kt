package store.chotdiy.nemo.nemo_app

import android.content.ComponentName
import android.content.Intent
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.provider.CalendarContract
import android.content.ContentUris
import android.content.pm.PackageManager
import android.Manifest
import android.media.MediaPlayer
import android.media.AudioManager
import android.speech.tts.TextToSpeech
import java.io.File
import java.util.Locale
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.EventChannel
import io.flutter.plugin.common.MethodChannel
import store.chotdiy.nemo.NemoMediaBridge
import store.chotdiy.nemo.NemoNotificationService

class MainActivity : FlutterActivity() {
    companion object {
        private const val METHOD_CHANNEL = "store.chotdiy.nemo/phone_bridge"
        private const val EVENT_CHANNEL = "store.chotdiy.nemo/phone_events"
    }

    private val mainHandler = Handler(Looper.getMainLooper())
    private var eventSink: EventChannel.EventSink? = null
    private var mediaBridge: NemoMediaBridge? = null
    private var syncMedia = false
    private var mediaBridgeStarted = false
    private var calendarResult: MethodChannel.Result? = null
    private val calendarPermissionCode = 7102
    private var previewMediaPlayer: MediaPlayer? = null
    private var previewTts: TextToSpeech? = null
    private var previewTtsReady = false
    private var pendingSpeak: (() -> Unit)? = null

    private val previewAudioManager by lazy { getSystemService(AUDIO_SERVICE) as AudioManager }
    private var previewFocus = false
    private val previewFocusListener = AudioManager.OnAudioFocusChangeListener { state ->
        if (state < 0) mainHandler.post { stopPreviewAudio() }
    }

    @Suppress("DEPRECATION")
    private fun acquirePreviewFocus(): Boolean {
        previewFocus = previewAudioManager.requestAudioFocus(
            previewFocusListener, AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN_TRANSIENT
        ) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        return previewFocus
    }

    @Suppress("DEPRECATION")
    private fun releasePreviewFocus() {
        if (previewFocus) previewAudioManager.abandonAudioFocus(previewFocusListener)
        previewFocus = false
    }

    private fun stopPreviewAudio() {
        try {
            previewMediaPlayer?.stop()
        } catch (_: Exception) {}
        try {
            previewMediaPlayer?.release()
        } catch (_: Exception) {}
        previewMediaPlayer = null
        releasePreviewFocus()
        try {
            previewTts?.stop()
        } catch (_: Exception) {}
    }

    private fun speakWithTts(text: String, language: String, pitch: Float, rate: Float) {
        val runSpeak = {
            try {
                val locale = if (language.startsWith("en")) Locale.US else Locale("vi", "VN")
                previewTts?.language = locale
                previewTts?.setPitch(pitch.coerceIn(0.5f, 2.0f))
                previewTts?.setSpeechRate(rate.coerceIn(0.5f, 2.0f))
                previewTts?.speak(text, TextToSpeech.QUEUE_FLUSH, null, "nemo_preview")
            } catch (_: Exception) {}
        }
        if (previewTts == null) {
            pendingSpeak = { runSpeak() }
            previewTts = TextToSpeech(applicationContext) { status ->
                mainHandler.post {
                    previewTtsReady = (status == TextToSpeech.SUCCESS)
                    val task = pendingSpeak
                    pendingSpeak = null
                    if (previewTtsReady) task?.invoke()
                }
            }
        } else if (previewTtsReady) {
            runSpeak()
        } else {
            pendingSpeak = { runSpeak() }
        }
    }

    private fun readCalendar(result: MethodChannel.Result) {
        Thread {
            try {
                val start = System.currentTimeMillis()
                val end = start + 7L * 86400000L
                val uri = CalendarContract.Instances.CONTENT_URI.buildUpon().also {
                    ContentUris.appendId(it, start)
                    ContentUris.appendId(it, end)
                }.build()
                val columns = arrayOf("event_id", "title", "begin", "allDay", "calendar_displayName", "account_type", "rrule")
                val rows = mutableListOf<Map<String, Any>>()
                val cursor = contentResolver.query(uri, columns, "visible = 1 AND account_type = ?", arrayOf("com.google"), "begin ASC")
                    ?: throw IllegalStateException("Calendar unavailable")
                cursor.use {
                    while (it.moveToNext() && rows.size < 300) {
                        rows.add(mapOf("id" to it.getString(0), "title" to (it.getString(1) ?: ""),
                            "start_ms" to it.getLong(2), "all_day" to (it.getInt(3) != 0),
                            "calendar" to (it.getString(4) ?: "Google"), "source" to "Google",
                            "recurring" to !it.isNull(6)))
                    }
                }
                mainHandler.post { result.success(rows) }
            } catch (e: Exception) {
                mainHandler.post { result.error("READ", "Cannot read calendar", null) }
            }
        }.start()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == calendarPermissionCode) {
            val result = calendarResult ?: return
            calendarResult = null
            if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED) readCalendar(result)
            else result.error("PERMISSION", "Calendar access denied", null)
        }
    }

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)

        val messenger = flutterEngine.dartExecutor.binaryMessenger

        EventChannel(messenger, EVENT_CHANNEL).setStreamHandler(object : EventChannel.StreamHandler {
            override fun onListen(arguments: Any?, events: EventChannel.EventSink?) {
                eventSink = events
                startNativeBridge()
            }

            override fun onCancel(arguments: Any?) {
                eventSink = null
                mediaBridge?.setEnabled(false)
            }
        })

        MethodChannel(messenger, METHOD_CHANNEL).setMethodCallHandler { call, result ->
            when (call.method) {
                "readCalendar" -> {
                    if (call.argument<Boolean>("reminders") == true) {
                        result.error("UNAVAILABLE", "Apple Reminders is available on iPhone", null)
                    } else if (checkSelfPermission(Manifest.permission.READ_CALENDAR) == PackageManager.PERMISSION_GRANTED) {
                        readCalendar(result)
                    } else if (calendarResult == null) {
                        calendarResult = result
                        requestPermissions(arrayOf(Manifest.permission.READ_CALENDAR), calendarPermissionCode)
                    } else result.error("BUSY", "Permission request pending", null)
                }
                "openNotificationSettings" -> {
                    val intent = Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS).apply {
                        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                    }
                    startActivity(intent)
                    result.success(null)
                }
                "configureBridge" -> {
                    syncMedia = call.argument<Boolean>("media_sync_enabled") == true
                    mediaBridge?.setEnabled(syncMedia && eventSink != null)
                    val hideOtp = call.argument<Boolean>("hide_otp")
                    if (hideOtp != null) {
                        NemoNotificationService.hideOtpContent = hideOtp
                    }
                    val allowed = call.argument<List<String>>("allowed_apps")
                    if (allowed != null) {
                        NemoNotificationService.allowedAppIds = allowed.toSet()
                    }
                    tryStartMediaBridge()
                    result.success(null)
                }
                "mediaControl" -> {
                    val action = call.argument<String>("action") ?: ""
                    if (action.isNotEmpty()) {
                        mediaBridge?.dispatchTransportAction(action)
                    }
                    result.success(null)
                }
                "playAudioBytes" -> {
                    val bytes = call.argument<ByteArray>("bytes")
                    if (bytes == null || bytes.size < 44) {
                        result.error("INVALID_AUDIO", "Missing audio bytes", null)
                    } else {
                        stopPreviewAudio()
                        if (call.argument<Boolean>("studio") == true && !acquirePreviewFocus()) {
                            result.success(false)
                            return@setMethodCallHandler
                        }
                        val outFile = File(cacheDir, "nemo_voice_preview.wav")
                        try {
                            outFile.writeBytes(bytes)
                            val player = MediaPlayer()
                            previewMediaPlayer = player
                            player.setDataSource(outFile.absolutePath)
                            player.setOnCompletionListener { if (previewMediaPlayer === it) stopPreviewAudio() }
                            player.setOnErrorListener { mp, _, _ ->
                                if (previewMediaPlayer === mp) stopPreviewAudio()
                                true
                            }
                            player.prepare()
                            player.start()
                            result.success(true)
                        } catch (e: Exception) {
                            stopPreviewAudio()
                            result.error("PLAY_FAILED", e.message, null)
                        } finally {
                            outFile.delete()
                        }
                    }
                }
                "isPreviewPlaying" -> result.success(previewMediaPlayer?.isPlaying == true)
                "setPreviewPaused" -> {
                    val player = previewMediaPlayer
                    if (player == null) result.success(false)
                    else {
                        if (call.argument<Boolean>("paused") == true) player.pause() else player.start()
                        result.success(true)
                    }
                }
                "speakPreview" -> {
                    val text = call.argument<String>("text") ?: ""
                    val language = call.argument<String>("language") ?: "vi-VN"
                    val pitch = (call.argument<Double>("pitch") ?: 1.0).toFloat()
                    val rate = (call.argument<Double>("rate") ?: 1.0).toFloat()
                    if (text.isEmpty()) {
                        result.error("INVALID_TEXT", "Missing preview text", null)
                    } else {
                        stopPreviewAudio()
                        speakWithTts(text, language, pitch, rate)
                        result.success(true)
                    }
                }
                "stopPreviewAudio" -> {
                    stopPreviewAudio()
                    result.success(null)
                }
                else -> result.notImplemented()
            }
        }
    }

    override fun onResume() {
        super.onResume()
        if (eventSink != null) {
            tryStartMediaBridge()
        }
    }

    private fun startNativeBridge() {
        NemoNotificationService.onNotificationCaptured = { payload ->
            val out = HashMap<String, Any>(payload).apply {
                put("kind", "notification")
            }
            mainHandler.post { eventSink?.success(out) }
        }
        if (mediaBridge == null) {
            mediaBridge = NemoMediaBridge(applicationContext) { payload ->
                val out = HashMap<String, Any>(payload).apply {
                    put("kind", "media")
                }
                mainHandler.post { eventSink?.success(out) }
            }
        }
        mediaBridge?.setEnabled(syncMedia)
        tryStartMediaBridge()
    }

    private fun tryStartMediaBridge() {
        if (mediaBridgeStarted) return
        val bridge = mediaBridge ?: return
        try {
            bridge.start(ComponentName(this, NemoNotificationService::class.java))
            mediaBridgeStarted = true
        } catch (_: SecurityException) {
            // Notification Access permission not yet granted by user; keep app functional.
        }
    }

    override fun onDestroy() {
        stopPreviewAudio()
        previewTts?.shutdown()
        previewTts = null
        previewTtsReady = false
        pendingSpeak = null
        NemoNotificationService.onNotificationCaptured = null
        if (mediaBridgeStarted) {
            mediaBridge?.stop()
            mediaBridgeStarted = false
        }
        mediaBridge = null
        eventSink = null
        super.onDestroy()
    }
}
