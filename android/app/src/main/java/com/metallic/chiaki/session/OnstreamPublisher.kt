package com.metallic.chiaki.session

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.util.Log
import io.livekit.android.LiveKit
import io.livekit.android.LiveKitOverrides
import io.livekit.android.AudioOptions
import io.livekit.android.room.Room
import io.livekit.android.room.track.LocalAudioTrack
import io.livekit.android.room.track.LocalAudioTrackOptions
import io.livekit.android.room.track.LocalVideoTrack
import io.livekit.android.room.track.LocalVideoTrackOptions
import io.livekit.android.room.track.VideoCaptureParameter
import io.livekit.android.room.track.VideoEncoding
import io.livekit.android.room.participant.VideoTrackPublishOptions
import io.livekit.android.room.participant.AudioTrackPublishOptions
import kotlinx.coroutines.CancellationException

class OnstreamPublisher(context: Context) {

    companion object {
        private const val TAG = "ONSTREAM"
        private const val SERVER_URL =
            "wss://onstream-xgkapp2s.livekit.cloud"
    }

    private val appContext =
        context.applicationContext

    private val audioDevice =
        OnstreamAudioDevice()

    private val room: Room = LiveKit.create(
        appContext,
        overrides = LiveKitOverrides(
            audioOptions = AudioOptions(
                disableAudioPrewarming = true
            )
        )
    )

    private var connected = false

    private var videoTrack: LocalVideoTrack? = null

    private var audioTrack: LocalAudioTrack? = null

    suspend fun connect(token: String): Boolean {

        if (connected) return true

        if (token.isBlank()) return false

        return try {

            room.connect(SERVER_URL, token)

            connected = true

            publishVideo()

            try {

                publishGameAudio()

            } catch (e: CancellationException) {

                throw e

            } catch (e: Exception) {

                Log.e(TAG, "Erro no audio do PS4", e)

                audioDevice.stop()
            }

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
            videoCodec = "h264",
            stream = "onstream"
        )

        room.localParticipant.publishVideoTrack(
            track,
            publishOptions
        )

        Log.i(TAG, "ONSTREAM 720p 30FPS H264")
    }

    private suspend fun publishGameAudio() {

        if (
            appContext.checkSelfPermission(
                Manifest.permission.RECORD_AUDIO
            ) == PackageManager.PERMISSION_GRANTED
        ) {

            Log.w(
                TAG,
                "Audio bloqueado: desative a permissao de microfone"
            )

            return
        }

        val options = LocalAudioTrackOptions(
            noiseSuppression = false,
            echoCancellation = false,
            autoGainControl = false,
            highPassFilter = false,
            typingNoiseDetection = false
        )

        val track = room.localParticipant.createAudioTrack(
            name = "onstream-game-audio",
            options = options
        )

        audioTrack = track

        track.setAudioBufferCallback(audioDevice)

        audioDevice.start()

        val published =
            room.localParticipant.publishAudioTrack(
                track,
                AudioTrackPublishOptions(
                    name = "onstream-game-audio",
                    audioBitrate = 96000,
                    dtx = false,
                    red = true,
                    stream = "onstream"
                )
            )

        if (!published) {

            audioDevice.stop()

            track.dispose()

            audioTrack = null

            Log.e(TAG, "Falha ao publicar audio")

            return
        }

        Log.i(TAG, "Audio original do PS4 publicado")
    }

    fun disconnect() {

        audioDevice.stop()

        try {
            videoTrack?.stopCapture()
        } catch (_: Exception) {}

        try {
            room.disconnect()
        } catch (_: Exception) {}

        try {
            audioTrack?.dispose()
        } catch (_: Exception) {}

        try {
            videoTrack?.dispose()
        } catch (_: Exception) {}

        audioTrack = null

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
