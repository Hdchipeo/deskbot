package store.chotdiy.nemo

import android.content.ComponentName
import android.content.Context
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.util.Base64

/**
 * Observes active Android MediaSessions (Spotify, YouTube Music, Zing MP3, etc.)
 * with bounded callback coalescing and executes reverse transport actions from Deskbot-2.
 */
class NemoMediaBridge(
    private val context: Context,
    private val onMediaUpdated: (Map<String, Any>) -> Unit
) {
    private val mainHandler = Handler(Looper.getMainLooper())
    private val manager = context.getSystemService(Context.MEDIA_SESSION_SERVICE) as MediaSessionManager
    private var activeController: MediaController? = null
    private var debounceRunnable: Runnable? = null

    private var previousArt: String? = null
    private var enabled = false
    private val heartbeat = Runnable { emitSnapshot() }

    fun setEnabled(value: Boolean) {
        if (enabled == value) return
        enabled = value
        previousArt = null
        mainHandler.removeCallbacks(heartbeat)
        if (value) scheduleEmit()
    }

    private fun thumbnail(bitmap: Bitmap): String {
        val source = if (android.os.Build.VERSION.SDK_INT >= 26 &&
            bitmap.config == Bitmap.Config.HARDWARE) bitmap.copy(Bitmap.Config.ARGB_8888, false) else bitmap
        val side = minOf(source.width, source.height)
        val x = (source.width - side) / 2
        val y = (source.height - side) / 2
        val small = Bitmap.createBitmap(52, 52, Bitmap.Config.RGB_565)
        Canvas(small).drawBitmap(source, Rect(x,y,x+side,y+side), Rect(0,0,52,52),
            Paint(Paint.FILTER_BITMAP_FLAG))
        val data = java.nio.ByteBuffer.allocate(small.byteCount)
        small.copyPixelsToBuffer(data)
        small.recycle()
        if (source !== bitmap) source.recycle()
        return Base64.encodeToString(data.array(), Base64.NO_WRAP)
    }

    private val controllerCallback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = scheduleEmit()
        override fun onPlaybackStateChanged(state: PlaybackState?) = scheduleEmit()
    }

    private val sessionsListener = MediaSessionManager.OnActiveSessionsChangedListener { list ->
        bindPrimaryController(list)
    }

    fun start(listenerComponent: ComponentName) {
        val current = manager.getActiveSessions(listenerComponent)
        bindPrimaryController(current)
        manager.addOnActiveSessionsChangedListener(sessionsListener, listenerComponent, mainHandler)
    }

    fun stop() {
        mainHandler.removeCallbacks(heartbeat)
        debounceRunnable?.let { mainHandler.removeCallbacks(it) }
        activeController?.unregisterCallback(controllerCallback)
        activeController = null
        manager.removeOnActiveSessionsChangedListener(sessionsListener)
    }

    fun dispatchTransportAction(action: String) {
        val controls = activeController?.transportControls ?: return
        when (action) {
            "play" -> controls.play()
            "pause" -> controls.pause()
            "toggle" -> {
                val st = activeController?.playbackState?.state
                if (st == PlaybackState.STATE_PLAYING) controls.pause() else controls.play()
            }
            "next" -> controls.skipToNext()
            "prev" -> controls.skipToPrevious()
        }
    }

    private fun bindPrimaryController(controllers: List<MediaController>?) {
        activeController?.unregisterCallback(controllerCallback)
        activeController = controllers?.firstOrNull {
            it.playbackState?.state == PlaybackState.STATE_PLAYING
        } ?: controllers?.firstOrNull()
        activeController?.registerCallback(controllerCallback, mainHandler)
        scheduleEmit()
    }

    private fun scheduleEmit() {
        if (!enabled || debounceRunnable != null) return
        debounceRunnable = Runnable {
            debounceRunnable = null
            emitSnapshot()
        }
        mainHandler.postDelayed(debounceRunnable!!, 55L)
    }

    private fun emitSnapshot() {
        mainHandler.removeCallbacks(heartbeat)
        if (!enabled) return
        val ctrl = activeController
        val meta = ctrl?.metadata
        val pb = ctrl?.playbackState
        val stateName = when (pb?.state) {
            PlaybackState.STATE_PLAYING -> "playing"
            PlaybackState.STATE_PAUSED -> "paused"
            else -> "stopped"
        }
        val title = meta?.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty()
        val artist = meta?.getString(MediaMetadata.METADATA_KEY_ARTIST).orEmpty()
        val album = meta?.getString(MediaMetadata.METADATA_KEY_ALBUM).orEmpty()
        val durationMs = meta?.getLong(MediaMetadata.METADATA_KEY_DURATION) ?: 0L
        val rate = pb?.playbackSpeed?.takeIf { it.isFinite() && it in 0f..8f } ?: 1f
        val valid = pb != null && pb.position >= 0 && pb.lastPositionUpdateTime > 0
        val elapsed = if (valid && stateName == "playing") {
            (SystemClock.elapsedRealtime() - pb!!.lastPositionUpdateTime).coerceAtLeast(0)
        } else 0L
        val posMs = ((pb?.position ?: 0L).coerceAtLeast(0) + (elapsed * rate).toLong())
            .coerceAtMost(if (durationMs > 0L) durationMs else Long.MAX_VALUE)
        if (valid && stateName == "playing") mainHandler.postDelayed(heartbeat, 1500L)
        val pkg = ctrl?.packageName.orEmpty()
        val (source, accent) = when {
            pkg.contains("spotify") -> "SPOTIFY" to "0x1DB954"
            pkg == "com.google.android.apps.youtube.music" -> "YT MUSIC" to "0xFF0033"
            pkg == "com.google.android.youtube" -> "YOUTUBE" to "0xFF0033"
            pkg == "com.soundcloud.android" -> "SOUNDCLOUD" to "0xFF5500"
            pkg.contains("zing") -> "ZING MP3" to "0x8A56FF"
            else -> "MUSIC" to "0x26D9FF"
        }

        val extra = mutableMapOf<String, Any>("rate" to if (valid) rate.toDouble() else 0.0, "heartbeat" to valid)
        val bitmap = meta?.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART)
            ?: meta?.getBitmap(MediaMetadata.METADATA_KEY_ART)
            ?: meta?.getBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON)
        if (stateName == "stopped") previousArt = null
        else if (bitmap != null && !bitmap.isRecycled) {
            val key = "$pkg|$title|$artist|$album|$durationMs|${bitmap.generationId}"
            if (previousArt != key) {
                runCatching { thumbnail(bitmap) }.onSuccess {
                    extra["cover565"] = it
                    previousArt = key
                }
            }
        }
        onMediaUpdated(
            extra + mapOf(
                "state" to stateName,
                "source" to source,
                "title" to title.take(79),
                "artist" to artist.take(63),
                "album" to album.take(95),
                "duration_ms" to durationMs,
                "position_ms" to posMs,
                "ts_ms" to System.currentTimeMillis(),
                "accent_rgb" to accent
            )
        )
    }
}
