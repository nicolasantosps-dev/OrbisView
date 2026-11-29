package com.metallic.chiaki.session

import android.content.Context
import android.util.Log
import io.livekit.android.LiveKit
import io.livekit.android.room.Room

class OnstreamPublisher(context: Context) {

    companion object {
        private const val TAG = "ONSTREAM"
        private const val SERVER_URL =
            "wss://onstream-xgkapp2s.livekit.cloud"
    }

    private val room: Room =
        LiveKit.create(context.applicationContext)

    private var connected = false

    suspend fun connect(token: String): Boolean {

        if (connected) return true

        if (token.isBlank()) return false

        return try {

            room.connect(SERVER_URL, token)

            connected = true

            Log.i(TAG, "LiveKit conectado")

            true

        } catch (e: Exception) {

            connected = false

            Log.e(TAG, "Erro de conexao", e)

            false
        }
    }

    fun disconnect() {

        room.disconnect()

        connected = false

        Log.i(TAG, "LiveKit desconectado")
    }

    fun isConnected(): Boolean {
        return connected
    }

    fun getRoom(): Room {
        return room
    }
}
