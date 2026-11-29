package com.metallic.chiaki.session

import android.media.MediaCodec
import android.media.MediaFormat
import android.view.Surface
import android.util.Log

class OnstreamDecoder {

    companion object {
        private const val TAG = "ONSTREAM-DECODER"
        private const val MIME = "video/avc"
    }

    private var decoder: MediaCodec? = null
    private var running = false
    private var waitingKeyframe = true
    private var timestamp = 0L

    @Synchronized
    fun start(
        surface: Surface,
        width: Int,
        height: Int
    ): Boolean {

        stop()

        return try {

            val format = MediaFormat.createVideoFormat(
                MIME,
                width,
                height
            )

            format.setInteger(
                MediaFormat.KEY_MAX_INPUT_SIZE,
                4 * 1024 * 1024
            )

            val codec =
                MediaCodec.createDecoderByType(MIME)

            decoder = codec

            codec.configure(
                format,
                surface,
                null,
                0
            )

            codec.start()

            running = true
            waitingKeyframe = true
            timestamp = 0L

            Log.i(TAG, "Decoder iniciado")

            true

        } catch (e: Exception) {

            Log.e(TAG, "Falha ao iniciar decoder", e)

            stop()

            false
        }
    }

    @Synchronized
    fun push(
        data: ByteArray,
        reset: Boolean
    ) {

        val codec = decoder ?: return

        if (!running) return

        try {

            drain(codec)

            if (reset) {
                codec.flush()
                waitingKeyframe = true
            }

            if (waitingKeyframe && !hasIdr(data)) {
                return
            }

            val index =
                codec.dequeueInputBuffer(10000)

            if (index < 0) {
                waitingKeyframe = true
                return
            }

            val buffer =
                codec.getInputBuffer(index)

            if (buffer == null ||
                buffer.capacity() < data.size
            ) {

                codec.queueInputBuffer(
                    index, 0, 0, timestamp, 0
                )

                waitingKeyframe = true

                return
            }

            buffer.clear()
            buffer.put(data)

            timestamp = System.nanoTime() / 1000L

            codec.queueInputBuffer(
                index,
                0,
                data.size,
                timestamp,
                0
            )

            waitingKeyframe = false

            drain(codec)

        } catch (e: Exception) {

            waitingKeyframe = true

            Log.e(TAG, "Erro ao decodificar frame", e)
        }
    }

    private fun drain(codec: MediaCodec) {

        val info = MediaCodec.BufferInfo()

        while (true) {

            val index =
                codec.dequeueOutputBuffer(info, 0)

            when {

                index >= 0 -> {

                    codec.releaseOutputBuffer(
                        index,
                        info.size > 0
                    )
                }

                index ==
                    MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {

                    Log.i(
                        TAG,
                        "Formato: ${codec.outputFormat}"
                    )
                }

                else -> return
            }
        }
    }

    private fun hasIdr(data: ByteArray): Boolean {

        var i = 0

        while (i + 3 < data.size) {

            if (
                data[i].toInt() == 0 &&
                data[i + 1].toInt() == 0
            ) {

                var offset = -1

                if (data[i + 2].toInt() == 1) {

                    offset = i + 3

                } else if (
                    i + 4 < data.size &&
                    data[i + 2].toInt() == 0 &&
                    data[i + 3].toInt() == 1
                ) {

                    offset = i + 4
                }

                if (offset in data.indices) {

                    val type =
                        data[offset].toInt() and 31

                    if (type == 5) return true
                }
            }

            i++
        }

        return false
    }

    @Synchronized
    fun stop() {

        running = false
        waitingKeyframe = true

        val codec = decoder

        decoder = null

        try {
            codec?.stop()
        } catch (_: Exception) {}

        try {
            codec?.release()
        } catch (_: Exception) {}

        Log.i(TAG, "Decoder encerrado")
    }
}
