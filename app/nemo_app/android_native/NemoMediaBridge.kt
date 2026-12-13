package store.chotdiy.nemo

import android.content.ComponentName
import android.content.Context
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper

/**
 * Observes active Android MediaSessions (Spotify, YouTube Music, Zing MP3, etc.)
 * with 500ms debounce and executes reverse transport actions from Deskbot-2.
 */
class NemoMediaBridge(
    private val context: Context,
    private val onMediaUpdated: (Map<String, Any>) -> Unit
) {
    private val mainHandler = Handler(Looper.getMainLooper())
    private val manager = context.getSystemService(Context.MEDIA_SESSION_SERVICE) as MediaSessionManager
    private var activeController: MediaController? = null
    private var debounceRunnable: Runnable? = null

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
        debounceRunnable?.let { mainHandler.removeCallbacks(it) }
        debounceRunnable = Runnable { emitSnapshot() }
        mainHandler.postDelayed(debounceRunnable!!, 500L)
    }

    private fun emitSnapshot() {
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
        val durationMs = meta?.getLong(MediaMetadata.METADATA_KEY_DURATION) ?: 0L
        val posMs = pb?.position ?: 0L
        val pkg = ctrl?.packageName.orEmpty()
        val (source, accent) = when {
            pkg.contains("spotify") -> "SPOTIFY" to "0x1DB954"
            pkg.contains("youtube") -> "YT MUSIC" to "0xFF0033"
            pkg.contains("zing") -> "ZING MP3" to "0x8A56FF"
            else -> "MUSIC" to "0x26D9FF"
        }

        onMediaUpdated(
            mapOf(
                "state" to stateName,
                "source" to source,
                "title" to title.take(79),
                "artist" to artist.take(63),
                "duration_ms" to durationMs,
                "position_ms" to posMs,
                "ts_ms" to System.currentTimeMillis(),
                "accent_rgb" to accent
            )
        )
    }
}
