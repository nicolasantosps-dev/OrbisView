package com.metallic.chiaki.session

import android.media.AudioFormat
import io.livekit.android.audio.AudioBufferCallback
import java.nio.ByteBuffer
import java.nio.ByteOrder

class OnstreamAudioDevice : AudioBufferCallback {

    private val source = OnstreamAudio()

    private val lock = Any()

    private val capacity = 48000 * 2

    private val samples = ShortArray(capacity)

    private var readIndex = 0

    private var writeIndex = 0

    private var available = 0

    @Volatile
    private var running = false

    fun start() {

        stop()

        running = true

        source.start { pcm, rate, channels ->

            if (running && rate == 48000) {

                val input = ByteBuffer.wrap(pcm)
                    .order(ByteOrder.LITTLE_ENDIAN)

                synchronized(lock) {

                    if (running) {

                        while (
                            input.remaining() >= channels * 2
                        ) {

                            val left = input.short

                            val right =
                                if (channels == 2)
                                    input.short
                                else
                                    left

                            push(left)
                            push(right)
                        }

                        val maxSamples = 19200

                        if (available > maxSamples) {

                            val drop =
                                available - maxSamples

                            readIndex =
                                (readIndex + drop) % capacity

                            available -= drop
                        }
                    }
                }
            }
        }
    }

    private fun push(sample: Short) {

        if (available == capacity) {

            readIndex =
                (readIndex + 1) % capacity

            available--
        }

        samples[writeIndex] = sample

        writeIndex =
            (writeIndex + 1) % capacity

        available++
    }

    private fun pop(): Short {

        if (available == 0) return 0

        val value = samples[readIndex]

        readIndex =
            (readIndex + 1) % capacity

        available--

        return value
    }

    override fun onBuffer(
        buffer: ByteBuffer,
        audioFormat: Int,
        channelCount: Int,
        sampleRate: Int,
        bytesRead: Int,
        captureTimeNs: Long
    ): Long {

        val output = buffer.duplicate()

        output.clear()

        output.order(ByteOrder.LITTLE_ENDIAN)

        // Never forward microphone samples.

        while (output.hasRemaining()) {
            output.put(0.toByte())
        }

        output.clear()

        if (!running) return 0L

        if (sampleRate != 48000) return 0L

        if (
            audioFormat != AudioFormat.ENCODING_PCM_16BIT &&
            audioFormat != AudioFormat.ENCODING_DEFAULT
        ) {
            return 0L
        }

        if (channelCount !in 1..2) return 0L

        synchronized(lock) {

            while (
                output.remaining() >= channelCount * 2 &&
                available >= 2
            ) {

                val left = pop()

                val right = pop()

                if (channelCount == 2) {

                    output.putShort(left)

                    output.putShort(right)

                } else {

                    val mono =
                        (left.toInt() + right.toInt()) / 2

                    output.putShort(mono.toShort())
                }
            }
        }

        return 0L
    }

    fun stop() {

        running = false

        source.stop()

        synchronized(lock) {

            readIndex = 0

            writeIndex = 0

            available = 0
        }
    }
}
