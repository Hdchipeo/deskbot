package store.chotdiy.nemo.nemo_app

import android.content.ComponentName
import android.content.Intent
import android.os.Handler
import android.os.Looper
import android.provider.Settings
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
