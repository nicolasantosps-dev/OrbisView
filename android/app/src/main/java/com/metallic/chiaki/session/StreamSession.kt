// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.session

import android.app.AlertDialog
import android.content.Context
import android.graphics.SurfaceTexture
import android.text.InputType
import android.view.*
import android.widget.EditText
import android.widget.Toast
import androidx.lifecycle.LiveData
import androidx.lifecycle.MutableLiveData
import com.metallic.chiaki.common.LogManager
import com.metallic.chiaki.lib.*
import kotlinx.coroutines.*

sealed class StreamState
object StreamStateIdle: StreamState()
object StreamStateConnecting: StreamState()
object StreamStateConnected: StreamState()
data class StreamStateCreateError(val error: CreateError): StreamState()
data class StreamStateQuit(val reason: QuitReason, val reasonString: String?): StreamState()
data class StreamStateLoginPinRequest(val pinIncorrect: Boolean): StreamState()

class StreamSession(
    val connectInfo: ConnectInfo,
    val logManager: LogManager,
    val logVerbose: Boolean,
    val input: StreamInput
) {
    var session: Session? = null
        private set

    private val _state =
        MutableLiveData<StreamState>(StreamStateIdle)

    val state: LiveData<StreamState>
        get() = _state

    private val _rumbleState =
        MutableLiveData<RumbleEvent>(RumbleEvent(0U, 0U))

    val rumbleState: LiveData<RumbleEvent>
        get() = _rumbleState

    private var surfaceTexture: SurfaceTexture? = null
    private var surface: Surface? = null

    private var publisher: OnstreamPublisher? = null
    private var publisherJob: Job? = null
    private var publisherDialog: AlertDialog? = null
    private var publisherAsked = false
    private var streamContext: Context? = null

    private val publisherScope =
        CoroutineScope(SupervisorJob() + Dispatchers.Main)

    init {
        input.controllerStateChangedCallback = {
            session?.setControllerState(it)
        }
    }

    private fun askPublisher() {
        val context = streamContext ?: return

        if (publisherAsked || session == null) return

        publisherAsked = true

        val tokenInput = EditText(context)

        tokenInput.hint = "Token do transmissor"
        tokenInput.inputType =
            InputType.TYPE_CLASS_TEXT or
            InputType.TYPE_TEXT_VARIATION_PASSWORD

        publisherDialog = AlertDialog.Builder(context)
            .setTitle("ONSTREAM LIVE")
            .setMessage("Conectar ao ONSTREAM WEB?")
            .setView(tokenInput)
            .setNegativeButton("Jogar sem transmitir") { _, _ ->
                tokenInput.text.clear()
            }
            .setPositiveButton("Conectar") { _, _ ->

                val token = tokenInput.text.toString().trim()
                tokenInput.text.clear()

                if (token.isNotEmpty()) {

                    publisherJob = publisherScope.launch {

                        try {
                            val client =
                                OnstreamPublisher(context)

                            publisher = client

                            val success = client.connect(token)

                            if (!success) {
                                client.disconnect()
                                publisher = null
                            }

                            Toast.makeText(
                                context,
                                if (success)
                                    "ONSTREAM conectado"
                                else
                                    "Falha na conexao ONSTREAM",
                                Toast.LENGTH_LONG
                            ).show()

                        } catch (e: CancellationException) {
                            throw e
                        } catch (e: Exception) {
                            publisher?.disconnect()
                            publisher = null

                            Toast.makeText(
                                context,
                                "Erro ONSTREAM",
                                Toast.LENGTH_LONG
                            ).show()
                        }
                    }
                }
            }
            .create()

        publisherDialog?.show()
    }

    fun shutdown() {

        publisherDialog?.dismiss()
        publisherDialog = null

        publisherJob?.cancel()
        publisherJob = null

        publisher?.disconnect()
        publisher = null

        publisherAsked = false

        session?.stop()
        session?.dispose()
        session = null

        _state.value = StreamStateIdle
    }

    fun pause() {
        shutdown()
    }

    fun resume() {

        if (session != null)
            return

        try {

            val session = Session(
                connectInfo,
                logManager.createNewFile().file.absolutePath,
                logVerbose
            )

            _state.value = StreamStateConnecting

            session.eventCallback = this::eventCallback

            session.start()

            val surface = surface

            if (surface != null)
                session.setSurface(surface)

            this.session = session

        } catch (e: CreateError) {

            _state.value = StreamStateCreateError(e)
        }
    }

    private fun eventCallback(event: Event) {

        when (event) {

            is ConnectedEvent -> {

                _state.postValue(StreamStateConnected)

                publisherScope.launch {
                    askPublisher()
                }
            }

            is QuitEvent -> {

                publisherScope.launch {
                    publisherDialog?.dismiss()
                    publisherJob?.cancel()
                    publisher?.disconnect()
                    publisher = null
                }

                _state.postValue(
                    StreamStateQuit(
                        event.reason,
                        event.reasonString
                    )
                )
            }

            is LoginPinRequestEvent ->

                _state.postValue(
                    StreamStateLoginPinRequest(
                        event.pinIncorrect
                    )
                )

            is RumbleEvent ->

                _rumbleState.postValue(event)
        }
    }

    fun attachToSurfaceView(surfaceView: SurfaceView) {

        streamContext = surfaceView.context

        surfaceView.holder.addCallback(
            object: SurfaceHolder.Callback {

                override fun surfaceCreated(
                    holder: SurfaceHolder
                ) {}

                override fun surfaceChanged(
                    holder: SurfaceHolder,
                    format: Int,
                    width: Int,
                    height: Int
                ) {

                    val surface = holder.surface

                    this@StreamSession.surface = surface

                    session?.setSurface(surface)
                }

                override fun surfaceDestroyed(
                    holder: SurfaceHolder
                ) {

                    this@StreamSession.surface = null

                    session?.setSurface(null)
                }
            }
        )
    }

    fun attachToTextureView(textureView: TextureView) {

        streamContext = textureView.context

        textureView.surfaceTextureListener =
            object: TextureView.SurfaceTextureListener {

                override fun onSurfaceTextureAvailable(
                    surface: SurfaceTexture,
                    width: Int,
                    height: Int
                ) {

                    if (surfaceTexture != null)
                        return

                    surfaceTexture = surface

                    this@StreamSession.surface =
                        Surface(surfaceTexture)

                    session?.setSurface(Surface(surface))
                }

                override fun onSurfaceTextureDestroyed(
                    surface: SurfaceTexture
                ): Boolean {

                    return surfaceTexture == null
                }

                override fun onSurfaceTextureSizeChanged(
                    surface: SurfaceTexture,
                    width: Int,
                    height: Int
                ) {}

                override fun onSurfaceTextureUpdated(
                    surface: SurfaceTexture
                ) {}
            }

        val surfaceTexture = surfaceTexture

        if (surfaceTexture != null)
            textureView.setSurfaceTexture(surfaceTexture)
    }

    fun setLoginPin(pin: String) {

        session?.setLoginPin(pin)
    }
}
