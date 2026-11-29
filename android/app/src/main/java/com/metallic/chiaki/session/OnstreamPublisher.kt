package com.metallic.chiaki.session

import android.content.Context
import android.util.Log
import io.livekit.android.LiveKit
import io.livekit.android.room.Room
import io.livekit.android.room.track.LocalVideoTrack
import io.livekit.android.room.track.LocalVideoTrackOptions
import io.livekit.android.room.track.VideoCaptureParameter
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

        val published =
            room.localParticipant.publishVideoTrack(track)

        if (!published) {
            error("Falha ao publicar video")
        }

        Log.i(TAG, "Video ONSTREAM publicado")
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
