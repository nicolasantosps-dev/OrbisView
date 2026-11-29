package com.metallic.chiaki.session

import android.content.Context
import android.view.Surface
import android.util.Log

import livekit.org.webrtc.VideoCapturer
import livekit.org.webrtc.CapturerObserver
import livekit.org.webrtc.SurfaceTextureHelper

class OnstreamCapturer : VideoCapturer {

    companion object {
        private const val TAG = "ONSTREAM-CAPTURE"
    }

    private var helper: SurfaceTextureHelper? = null
    private var observer: CapturerObserver? = null
    private var surface: Surface? = null

    private val decoder = OnstreamDecoder()
    private val source = OnstreamVideo()

    @Volatile
    private var running = false

    override fun initialize(
        surfaceTextureHelper: SurfaceTextureHelper?,
        applicationContext: Context?,
        capturerObserver: CapturerObserver?
    ) {
        helper = surfaceTextureHelper
        observer = capturerObserver
    }

    @Synchronized
    override fun startCapture(
        width: Int,
        height: Int,
        framerate: Int
    ) {

        if (running) return

        val textureHelper = helper

        if (textureHelper == null) {

            observer?.onCapturerStarted(false)

            return
        }

        try {

            textureHelper.setTextureSize(
                width,
                height
            )

            val output =
                Surface(textureHelper.surfaceTexture)

            surface = output

            textureHelper.startListening { frame ->

                if (running) {
                    observer?.onFrameCaptured(frame)
                }
            }

            val started = decoder.start(
                output,
                width,
                height
            )

            if (!started) {

                textureHelper.stopListening()

                output.release()

                surface = null

                observer?.onCapturerStarted(false)

                return
            }

            running = true

            observer?.onCapturerStarted(true)

            source.start { data, reset ->

                if (running) {

                    decoder.push(data, reset)
                }
            }

            Log.i(
                TAG,
                "Captura ONSTREAM iniciada"
            )

        } catch (e: Exception) {

            Log.e(
                TAG,
                "Falha ao iniciar captura",
                e
            )

            stopCapture()

            observer?.onCapturerStarted(false)
        }
    }

    @Synchronized
    override fun stopCapture() {

        val wasRunning = running

        running = false

        source.stop()

        decoder.stop()

        helper?.stopListening()

        surface?.release()

        surface = null

        if (wasRunning) {
            observer?.onCapturerStopped()
        }

        Log.i(
            TAG,
            "Captura ONSTREAM encerrada"
        )
    }

    override fun changeCaptureFormat(
        width: Int,
        height: Int,
        framerate: Int
    ) {

        helper?.setTextureSize(
            width,
            height
        )
    }

    override fun dispose() {

        stopCapture()

        helper = null

        observer = null
    }

    override fun isScreencast(): Boolean {
        return false
    }
}
