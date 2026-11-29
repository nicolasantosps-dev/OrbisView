package com.metallic.chiaki.session

import android.content.Context
import android.util.Log
import io.livekit.android.LiveKit
import io.livekit.android.room.Room
import io.livekit.android.room.track.LocalVideoTrack
import io.livekit.android.room.track.LocalVideoTrackOptions
import io.livekit.android.room.track.VideoCaptureParameter
import io.livekit.android.room.track.VideoEncoding
import io.livekit.android.room.participant.VideoTrackPublishOptions
import kotlinx.coroutines.CancellationException

class OnstreamPublisher(context: Context) {

    companion object {
        private const val TAG = "ONSTREAM"
        private const val SERVER_URL =
            "wss://onstream-xgkapp2s.livekit.cloud"
    }

    private val room: Room =
        LiveKit.create(context.applicationContext)

    private var connected = false

    private var videoTrack: LocalVideoTrack? = null

    suspend fun connect(token: String): Boolean {

        if (connected) return true

        if (token.isBlank()) return false

        return try {

            room.connect(SERVER_URL, token)

            connected = true

            Log.i(TAG, "LiveKit conectado")

            publishVideo()

            true

        } catch (e: CancellationException) {

            disconnect()

            throw e

        } catch (e: Exception) {

            Log.e(TAG, "Erro ONSTREAM", e)

            disconnect()

            false
        }
    }

    private suspend fun publishVideo() {

        val capturer = OnstreamCapturer()

        val options = LocalVideoTrackOptions(
            captureParams = VideoCaptureParameter(
                width = 1280,
                height = 720,
                maxFps = 30
            )
        )

        val track = room.localParticipant.createVideoTrack(
            name = "onstream-gameplay",
            capturer = capturer,
            options = options
        )

        videoTrack = track

        track.startCapture()

        val publishOptions = VideoTrackPublishOptions(
            name = "onstream-gameplay",
            videoEncoding = VideoEncoding(
                maxBitrate = 2000000,
                maxFps = 30
            ),
            simulcast = false,
            videoCodec = "h264"
        )

        room.localParticipant.publishVideoTrack(
            track,
            publishOptions
        )

        Log.i(TAG, "ONSTREAM 720p 30FPS H264")
    }

    fun disconnect() {

        try {
            videoTrack?.stopCapture()
        } catch (_: Exception) {}

        try {
            room.disconnect()
        } catch (_: Exception) {}

        try {
            videoTrack?.dispose()
        } catch (_: Exception) {}

        videoTrack = null

        connected = false

        Log.i(TAG, "ONSTREAM desconectado")
    }

    fun isConnected(): Boolean {
        return connected
    }

    fun getRoom(): Room {
        return room
    }
}
