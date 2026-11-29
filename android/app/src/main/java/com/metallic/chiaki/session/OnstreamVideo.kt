package com.metallic.chiaki.session

import android.util.Log
import java.io.DataInputStream
import java.net.HttpURLConnection
import java.net.URL
import kotlinx.coroutines.*

class OnstreamVideo {

    companion object {
        private const val TAG = "ONSTREAM-VIDEO"
        private const val SOURCE =
            "http://127.0.0.1:8090/live"
        private const val MAX_FRAME =
            8 * 1024 * 1024
    }

    private val scope =
        CoroutineScope(SupervisorJob() + Dispatchers.IO)

    private var job: Job? = null

    @Volatile
    private var connection: HttpURLConnection? = null

    fun start(
        onFrame: (ByteArray, Boolean) -> Unit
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

                    var frames = 0L

                    while (isActive) {

                        val size = input.readInt()
                        val flags = input.readInt()

                        if (size <= 0 || size > MAX_FRAME) {
                            error("Frame invalido: $size")
                        }

                        val data = ByteArray(size)

                        input.readFully(data)

                        val reset = flags != 0

                        onFrame(data, reset)

                        frames++

                        if (frames % 120L == 0L) {
                            Log.i(
                                TAG,
                                "Frames recebidos: $frames"
                            )
                        }
                    }
                }

            } catch (e: CancellationException) {
                throw e

            } catch (e: Exception) {

                if (isActive) {
                    Log.e(TAG, "Erro de video", e)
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
