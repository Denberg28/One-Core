package com.denberg28.onecore.protocol

/* ============================================================================
   Protocol — Versioned Data Models (ProtocolModels.kt)
   Authoritative Android constants and typed models mirroring firmware
   one_core_config.h and one_core_types.h.
   ============================================================================ */

object ProtocolConfig {
    const val PROTO_VERSION = 1
    const val MAX_FRAME_LEN = 2048
    const val DEFAULT_HOST = "192.168.4.1"
    const val DEFAULT_PORT = 4210

    // Control — Safety bounds mirrored from core/include/one_core_config.h
    const val SERVO_PAN_MIN = 15f
    const val SERVO_PAN_MAX = 165f
    const val SERVO_PAN_NEUTRAL = 90f
    const val SERVO_TILT_MIN = 25f
    const val SERVO_TILT_MAX = 155f
    const val SERVO_TILT_NEUTRAL = 90f
    const val TT_MAX_INPUT = 0.85f

    // Connection — Command pacing and timeout policy
    const val CONNECT_TIMEOUT_MS = 3000
    const val READ_TIMEOUT_MS = 2000
    const val CMD_PACE_MS = 100L
    const val PING_INTERVAL_MS = 400L
    const val MAX_SEQ_STEPS = 16
}

enum class BrainState {
    DISCONNECTED,
    BOOT,
    IDLE_SAFE,
    ARMED,
    ACTIVE_DIRECT,
    ACTIVE_TRACK,
    ACTIVE_SEQUENCE,
    FAILSAFE;

    companion object {
        fun fromWire(value: String): BrainState =
            entries.firstOrNull { it.name == value } ?: IDLE_SAFE
    }
}

enum class SequenceOp(val wireCode: Int, val label: String) {
    MOVE_SERVO(1, "Move Servo (Pan, Tilt)"),
    DRIVE_TT(2, "Drive TT (Left, Right)"),
    TRACK_TARGET(3, "Track Lock (Hold ms, Approach 0/1)"),
    WAIT_MS(4, "Wait (Duration ms)"),
    WAIT_SENSOR_LT(5, "Wait Dist <= (cm)"),
    WAIT_INTENT(6, "Wait Intent (Class 0-7, Min Conf)");

    companion object {
        fun fromWire(code: Int): SequenceOp =
            entries.firstOrNull { it.wireCode == code } ?: WAIT_MS
    }
}

data class SequenceStepModel(
    val op: SequenceOp,
    val p1: Float,
    val p2: Float,
    val timeoutMs: Int = 5000
)

data class TelemetryModel(
    val uptimeMs: Long = 0,
    val state: BrainState = BrainState.DISCONNECTED,
    val fault: String = "NONE",
    val authority: String = "",
    val batteryV: Float = 0f,
    val batteryWarn: Boolean = false,
    val panDeg: Float = ProtocolConfig.SERVO_PAN_NEUTRAL,
    val tiltDeg: Float = ProtocolConfig.SERVO_TILT_NEUTRAL,
    val servosEnabled: Boolean = false,
    val ttLeft: Float = 0f,
    val ttRight: Float = 0f,
    val motorsEnabled: Boolean = false,
    val distanceCm: Float = 0f,
    val irLeft: Float = 0f,
    val irRight: Float = 0f,
    val auxSensor: Float = 0f,
    val trackerLocked: Boolean = false,
    val trackerConf: Float = 0f,
    val trackerErrX: Float = 0f,
    val trackerErrY: Float = 0f,
    val intentClass: Int = -1,
    val intentConf: Float = 0f,
    val learnedClasses: Int = 0,
    val panTrimDeg: Float = 0f,
    val tiltTrimDeg: Float = 0f,
    val gainScale: Float = 1f,
    val seqActive: Boolean = false,
    val seqStep: Int = 0,
    val seqTotal: Int = 0,
    val seqDone: Boolean = false,
    val wdCmdRemainingMs: Long = 0,
    val wdLinkRemainingMs: Long = 0,
    val generation: Int = 1,
    val incubationStage: String = "SEED",
    val experienceSamples: Long = 0,
    val intentAccuracy: Float = 0f,
    val hostPlatform: String = "unknown"
)

sealed class IncomingFrame {
    data class Ack(
        val reqSeq: Long,
        val cmd: String,
        val state: BrainState,
        val fw: String,
        val detail: String
    ) : IncomingFrame()

    data class Nack(
        val reqSeq: Long,
        val code: String,
        val message: String
    ) : IncomingFrame()

    data class Telemetry(val data: TelemetryModel) : IncomingFrame()

    data class Capsule(
        val rawSignedFrame: String,
        val generation: Int,
        val originPlatform: String
    ) : IncomingFrame()

    data class Invalid(val reason: String) : IncomingFrame()
}
