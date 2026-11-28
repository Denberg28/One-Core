package com.denberg28.onecore.state

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.protocol.IncomingFrame
import com.denberg28.onecore.protocol.ProtocolCodec
import com.denberg28.onecore.protocol.ProtocolConfig
import com.denberg28.onecore.protocol.SequenceStepModel
import com.denberg28.onecore.protocol.TelemetryModel
import com.denberg28.onecore.storage.LocalProfile
import com.denberg28.onecore.storage.LocalStore
import com.denberg28.onecore.transport.OneCoreClient
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/* ============================================================================
   State — Authoritative UI & Control ViewModel (OneCoreViewModel.kt)
   Owns connection state, latest firmware telemetry, manual targets, local
   profile persistence, periodic link pings, and lifecycle safe disarming.
   ============================================================================ */

data class OneCoreUiState(
    val host: String = ProtocolConfig.DEFAULT_HOST,
    val port: String = ProtocolConfig.DEFAULT_PORT.toString(),
    val clientId: String = "android-1",
    val connected: Boolean = false,
    val connectionMessage: String = "Disconnected",
    val firmwareVersion: String = "—",
    val lastBanner: String = "Ready (local-only mode)",
    val activeTab: AppTab = AppTab.CONTROL,
    val manual: ManualControlInput = ManualControlInput(),
    val trackApproach: Boolean = false,
    val telemetry: TelemetryModel = TelemetryModel(),
    val intentNames: List<String> = LocalProfile.defaultIntentNames(),
    val sequence: List<SequenceStepModel> = LocalProfile.defaultSequence(),
    val localCapsuleSummary: String = "No local capsule saved"
)

class OneCoreViewModel(application: Application) : AndroidViewModel(application) {
    private val store = LocalStore(application.filesDir)
    private val _uiState = MutableStateFlow(loadInitialState())
    val uiState: StateFlow<OneCoreUiState> = _uiState.asStateFlow()

    private val client = OneCoreClient(
        scope = viewModelScope,
        onFrame = ::handleIncomingFrame,
        onConnectionChanged = ::handleConnectionChanged
    )

    private var keepaliveJob: Job? = null

    private fun loadInitialState(): OneCoreUiState {
        val profile = store.load()
        val cap = store.loadCapsule()
        return OneCoreUiState(
            host = profile.host,
            port = profile.port.toString(),
            clientId = profile.clientId,
            intentNames = profile.intentNames,
            sequence = profile.sequence,
            localCapsuleSummary = if (cap != null) "Local capsule ready (${cap.length} B)" else "No local capsule saved"
        )
    }

    private fun persistProfile() {
        val s = _uiState.value
        val parsedPort = s.port.toIntOrNull()?.coerceIn(1, 65535) ?: ProtocolConfig.DEFAULT_PORT
        store.save(
            LocalProfile(
                host = s.host.trim().ifBlank { ProtocolConfig.DEFAULT_HOST },
                port = parsedPort,
                clientId = s.clientId.trim().ifBlank { "android-1" },
                intentNames = s.intentNames,
                sequence = s.sequence
            )
        )
    }

    fun updateEndpoint(host: String, port: String) {
        _uiState.update { it.copy(host = host, port = port) }
        persistProfile()
    }

    fun connect(takeover: Boolean = false) {
        val s = _uiState.value
        val parsedPort = s.port.toIntOrNull()?.coerceIn(1, 65535) ?: ProtocolConfig.DEFAULT_PORT
        persistProfile()
        client.connect(s.host.trim(), parsedPort, s.clientId, takeover = takeover)
    }

    fun disconnect() {
        keepaliveJob?.cancel()
        keepaliveJob = null
        _uiState.update {
            it.copy(
                manual = it.manual.copy(ttLeft = 0f, ttRight = 0f),
                telemetry = TelemetryModel(state = BrainState.DISCONNECTED)
            )
        }
        client.disconnect(sendDisarmFirst = true, clientId = _uiState.value.clientId)
    }

    fun selectTab(tab: AppTab) {
        _uiState.update { state ->
            val sanitized = ControlSafetyPolicy.onTabChanged(tab, state.manual)
            state.copy(activeTab = tab, manual = sanitized)
        }
    }

    fun onAppBackgrounded() {
        val s = _uiState.value
        val decision = ControlSafetyPolicy.onAppBackgrounded(
            connected = s.connected,
            state = s.telemetry.state,
            currentManual = s.manual
        )
        _uiState.update { it.copy(manual = decision.sanitizedManual) }
        if (decision.shouldSendDisarm) {
            sendSimple("disarm")
            _uiState.update { it.copy(lastBanner = "Auto-disarmed on background") }
        }
    }

    // Control — Explicit authority & safety actions
    fun arm() = sendSimple("arm")
    fun disarm() {
        _uiState.update { it.copy(manual = it.manual.copy(ttLeft = 0f, ttRight = 0f)) }
        sendSimple("disarm")
    }

    fun estop() {
        _uiState.update { it.copy(manual = it.manual.copy(ttLeft = 0f, ttRight = 0f)) }
        sendSimple("estop")
    }

    fun clearFault() = sendSimple("clear_fault")

    fun setMode(mode: String) {
        if (!client.isConnected()) return
        client.sendFrame(ProtocolCodec.buildModeCommand(client.nextSeq(), _uiState.value.clientId, mode))
    }

    fun updateManual(panDeg: Float? = null, tiltDeg: Float? = null, ttLeft: Float? = null, ttRight: Float? = null) {
        val next = ControlSafetyPolicy.clampManual(
            _uiState.value.manual.copy(
                panDeg = panDeg ?: _uiState.value.manual.panDeg,
                tiltDeg = tiltDeg ?: _uiState.value.manual.tiltDeg,
                ttLeft = ttLeft ?: _uiState.value.manual.ttLeft,
                ttRight = ttRight ?: _uiState.value.manual.ttRight
            )
        )
        _uiState.update { it.copy(manual = next) }
        sendDirectNow(next)
    }

    fun centerServosAndStopMotors() {
        val neutral = ManualControlInput()
        _uiState.update { it.copy(manual = neutral) }
        sendDirectNow(neutral)
    }

    fun setTrackApproach(enabled: Boolean) {
        _uiState.update { it.copy(trackApproach = enabled) }
    }

    fun sendTargetObservation(errX: Float, errY: Float, distCm: Float = 45f, conf: Float = 0.9f) {
        if (!client.isConnected()) return
        val s = _uiState.value
        client.sendFrame(
            ProtocolCodec.buildTargetCommand(
                seq = client.nextSeq(),
                src = s.clientId,
                errX = errX,
                errY = errY,
                distCm = distCm,
                confidence = conf,
                approach = s.trackApproach
            )
        )
    }

    // Learning — Teach intent from live sensors & save/reset local ESP32 NVS
    fun renameIntent(classId: Int, newName: String) {
        if (classId !in 0..7) return
        _uiState.update { s ->
            val updated = s.intentNames.toMutableList()
            updated[classId] = newName.ifBlank { "Intent $classId" }
            s.copy(intentNames = updated)
        }
        persistProfile()
    }

    fun teachIntent(classId: Int, panDeg: Float, tiltDeg: Float, ttSpeed: Float) {
        if (!client.isConnected()) return
        client.sendFrame(
            ProtocolCodec.buildLearnSampleCommand(
                seq = client.nextSeq(),
                src = _uiState.value.clientId,
                classId = classId,
                panDeg = panDeg,
                tiltDeg = tiltDeg,
                ttSpeed = ttSpeed
            )
        )
    }

    fun resetLearning(resetAll: Boolean) {
        if (!client.isConnected()) return
        client.sendFrame(
            ProtocolCodec.buildLearnResetCommand(client.nextSeq(), _uiState.value.clientId, resetAll)
        )
    }

    fun reinforceIntent(classId: Int, positive: Boolean) {
        if (!client.isConnected() || classId !in 0..7) return
        client.sendFrame(
            ProtocolCodec.buildLearnFeedbackCommand(client.nextSeq(), _uiState.value.clientId, classId, positive)
        )
    }

    fun pullCapsuleFromBrain() = sendSimple("export_capsule")

    fun pushLocalCapsuleToBrain(merge: Boolean = false) {
        if (!client.isConnected()) return
        val saved = store.loadCapsule()
        if (saved == null) {
            _uiState.update { it.copy(lastBanner = "No local capsule saved on Android yet") }
            return
        }
        val frame = ProtocolCodec.buildImportCapsuleCommand(
            seq = client.nextSeq(),
            src = _uiState.value.clientId,
            signedCapsuleFrame = saved,
            merge = merge
        )
        if (frame == null) {
            _uiState.update { it.copy(lastBanner = "Local capsule failed CRC verification") }
            return
        }
        client.sendFrame(frame)
    }

    fun saveBrainProfile() = sendSimple("save_profile")

    // Sequence — Local edit + upload + run/stop
    fun updateSequence(steps: List<SequenceStepModel>) {
        val bounded = steps.take(ProtocolConfig.MAX_SEQ_STEPS)
        _uiState.update { it.copy(sequence = bounded) }
        persistProfile()
    }

    fun uploadSequence() {
        val steps = _uiState.value.sequence
        if (!client.isConnected() || steps.isEmpty()) return
        client.sendFrame(
            ProtocolCodec.buildSequenceUploadCommand(client.nextSeq(), _uiState.value.clientId, steps)
        )
    }

    fun startSequence() = sendSimple("seq_start")
    fun stopSequence() = sendSimple("seq_stop")

    private fun sendSimple(type: String) {
        if (!client.isConnected()) return
        client.sendFrame(ProtocolCodec.buildSimpleCommand(client.nextSeq(), _uiState.value.clientId, type))
    }

    private fun sendDirectNow(m: ManualControlInput) {
        val s = _uiState.value
        if (!s.connected) return
        val st = s.telemetry.state
        if (st == BrainState.ARMED || st == BrainState.ACTIVE_DIRECT) {
            client.sendFrame(
                ProtocolCodec.buildDirectCommand(
                    seq = client.nextSeq(),
                    src = s.clientId,
                    panDeg = m.panDeg,
                    tiltDeg = m.tiltDeg,
                    ttLeft = m.ttLeft,
                    ttRight = m.ttRight
                )
            )
        }
    }

    private fun handleConnectionChanged(connected: Boolean, statusMessage: String) {
        _uiState.update {
            it.copy(
                connected = connected,
                connectionMessage = statusMessage,
                telemetry = if (connected) it.telemetry else TelemetryModel(state = BrainState.DISCONNECTED)
            )
        }
        keepaliveJob?.cancel()
        if (connected) {
            keepaliveJob = viewModelScope.launch {
                var tick = 0
                while (isActive && client.isConnected()) {
                    delay(ProtocolConfig.CMD_PACE_MS)
                    val s = _uiState.value
                    // Refresh active direct motion at 10 Hz only while user is on Control tab in ACTIVE_DIRECT.
                    if (s.activeTab == AppTab.CONTROL && s.telemetry.state == BrainState.ACTIVE_DIRECT) {
                        sendDirectNow(s.manual)
                    } else if (tick % 4 == 0) {
                        // Separate link keepalive ping (never refreshes motion watchdog on firmware).
                        sendSimple("ping")
                    }
                    tick++
                }
            }
        }
    }

    private fun handleIncomingFrame(frame: IncomingFrame) {
        when (frame) {
            is IncomingFrame.Telemetry -> {
                _uiState.update { it.copy(telemetry = frame.data) }
            }

            is IncomingFrame.Ack -> {
                _uiState.update {
                    it.copy(
                        firmwareVersion = frame.fw.ifBlank { it.firmwareVersion },
                        telemetry = it.telemetry.copy(state = frame.state),
                        lastBanner = "ACK ${frame.cmd} -> ${frame.state.name}" +
                            if (frame.detail.isNotBlank()) " (${frame.detail})" else ""
                    )
                }
            }

            is IncomingFrame.Nack -> {
                _uiState.update {
                    it.copy(lastBanner = "REJECTED [${frame.code}]: ${frame.message}")
                }
            }

            is IncomingFrame.Capsule -> {
                val ok = store.saveCapsule(frame.rawSignedFrame)
                _uiState.update {
                    it.copy(
                        localCapsuleSummary = if (ok) {
                            "Saved Gen #${frame.generation} from ${frame.originPlatform} (${frame.rawSignedFrame.length} B)"
                        } else {
                            "Capsule save failed"
                        },
                        lastBanner = if (ok) {
                            "Pulled Brain Capsule Gen #${frame.generation} (${frame.originPlatform})"
                        } else {
                            "Failed to write local capsule"
                        }
                    )
                }
            }

            is IncomingFrame.Invalid -> {
                _uiState.update {
                    it.copy(lastBanner = "Frame ignored: ${frame.reason}")
                }
            }
        }
    }

    override fun onCleared() {
        keepaliveJob?.cancel()
        client.disconnect(sendDisarmFirst = true, clientId = _uiState.value.clientId)
        super.onCleared()
    }
}
