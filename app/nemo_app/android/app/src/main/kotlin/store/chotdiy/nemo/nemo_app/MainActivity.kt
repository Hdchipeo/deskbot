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
