package com.metallic.chiaki.session

import android.util.Log
import java.io.DataInputStream
import java.net.HttpURLConnection
import java.net.URL
import kotlinx.coroutines.*

class OnstreamAudio {

    companion object {
        private const val TAG = "ONSTREAM-AUDIO"

        private const val SOURCE =
            "http://127.0.0.1:8090/audio"

        private const val MAX_PACKET = 65536
    }

    private val scope =
        CoroutineScope(SupervisorJob() + Dispatchers.IO)

    private var job: Job? = null

    @Volatile
    private var connection: HttpURLConnection? = null

    fun start(
        onAudio: (ByteArray, Int, Int) -> Unit
    ) {

        stop()

        job = scope.launch {

            var conn: HttpURLConnection? = null

            try {

                conn = URL(SOURCE)
                    .openConnection() as HttpURLConnection

                connection = conn

                conn.connectTimeout = 5000
                conn.readTimeout = 5000
                conn.useCaches = false
                conn.requestMethod = "GET"

                conn.connect()

                if (conn.responseCode != 200) {
                    error("HTTP ${conn.responseCode}")
                }

                DataInputStream(
                    conn.inputStream.buffered()
                ).use { input ->

                    var packets = 0L

                    while (isActive) {

                        val size = input.readInt()

                        val sampleRate = input.readInt()

                        val channels = input.readInt()

                        if (
                            size <= 0 ||
                            size > MAX_PACKET ||
                            sampleRate <= 0 ||
                            channels !in 1..2 ||
                            size % (channels * 2) != 0
                        ) {
                            error("Pacote de audio invalido")
                        }

                        val pcm = ByteArray(size)

                        input.readFully(pcm)

                        onAudio(
                            pcm,
                            sampleRate,
                            channels
                        )

                        packets++

                        if (packets % 100L == 0L) {

                            Log.i(
                                TAG,
                                "Pacotes: $packets | " +
                                "${sampleRate}Hz | " +
                                "Canais: $channels"
                            )
                        }
                    }
                }

            } catch (e: CancellationException) {

                throw e

            } catch (e: Exception) {

                if (isActive) {
                    Log.e(TAG, "Erro de audio", e)
                }

            } finally {

                conn?.disconnect()

                if (connection === conn) {
                    connection = null
                }
            }
        }
    }

    fun stop() {

        job?.cancel()

        job = null

        connection?.disconnect()

        connection = null
    }
}
