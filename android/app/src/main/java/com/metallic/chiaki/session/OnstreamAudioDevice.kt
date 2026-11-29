package com.metallic.chiaki.session

import android.media.AudioFormat
import android.util.Log
import io.livekit.android.audio.AudioBufferCallback
import java.nio.ByteBuffer
import java.nio.ByteOrder

class OnstreamAudioDevice : AudioBufferCallback {

    private val source = OnstreamAudio()
    private val lock = Any()
    private val capacity = 96000
    private val samples = ShortArray(capacity)

    private var readIndex = 0
    private var writeIndex = 0
    private var available = 0
    private var inputRate = 48000
    private var phase = 0.0
    private var packets = 0L
    private var callbacks = 0L

    @Volatile
    private var running = false

    fun start() {
        stop()
        running = true

        source.start { pcm, rate, channels ->

            if (running && rate > 0 &&
                channels in 1..2) {

                val input = ByteBuffer.wrap(pcm)
                    .order(ByteOrder.LITTLE_ENDIAN)

                synchronized(lock) {

                    if (running) {

                        if (inputRate != rate) {
                            readIndex = 0
                            writeIndex = 0
                            available = 0
                            phase = 0.0
                            inputRate = rate
                        }

                        var peak = 0

                        while (
                            input.remaining() >= channels * 2
                        ) {

                            val left = input.short

                            val right =
                                if (channels == 2)
                                    input.short
                                else left

                            peak = maxOf(
                                peak,
                                kotlin.math.abs(left.toInt()),
                                kotlin.math.abs(right.toInt())
                            )

                            push(left)
                            push(right)
                        }

                        val maxSamples =
                            minOf(capacity, rate / 5 * 2)

                        if (available > maxSamples) {
                            val drop =
                                (available - maxSamples) / 2 * 2

                            readIndex =
                                (readIndex + drop) % capacity

                            available -= drop
                        }

                        packets++

                        if (packets % 100L == 0L) {
                            Log.i(
                                "ONSTREAM-AUDIO",
                                "PCM: $packets rate=$rate peak=$peak"
                            )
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

        // Clear original microphone data.
        while (output.hasRemaining()) {
            output.put(0.toByte())
        }

        output.clear()

        output.limit(
            bytesRead.coerceIn(0, output.capacity())
        )

        if (!running || sampleRate <= 0)
            return 0L

        if (
            audioFormat != AudioFormat.ENCODING_PCM_16BIT &&
            audioFormat != AudioFormat.ENCODING_DEFAULT
        ) return 0L

        if (channelCount !in 1..2)
            return 0L

        synchronized(lock) {

            callbacks++

            val ratio =
                inputRate.toDouble() / sampleRate

            while (
                output.remaining() >= channelCount * 2 &&
                available >= 2
            ) {

                val left = samples[readIndex]

                val right =
                    samples[(readIndex + 1) % capacity]

                if (channelCount == 2) {

                    output.putShort(left)
                    output.putShort(right)

                } else {

                    val mono =
                        (left.toInt() + right.toInt()) / 2

                    output.putShort(mono.toShort())
                }

                phase += ratio

                while (phase >= 1.0 && available >= 2) {
                    pop()
                    pop()
                    phase -= 1.0
                }

                if (available < 2) {
                    phase = 0.0
                }
            }

            if (callbacks % 100L == 0L) {

                Log.i(
                    "ONSTREAM-AUDIO",
                    "LiveKit: $callbacks rate=$sampleRate buffer=$available"
                )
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
            phase = 0.0
            packets = 0L
            callbacks = 0L
        }
    }
}
