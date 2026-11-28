package com.denberg28.onecore.state

import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.protocol.ProtocolConfig

/* ============================================================================
   Safety Policy — Lifecycle & Tab-Switch Rules (ControlSafetyPolicy.kt)
   Pure Kotlin policy governing safe transitions when the Android app is
   backgrounded, switches tabs, or loses link. Directly unit-tested in Gate C.
   ============================================================================ */

enum class AppTab { CONTROL, SEQUENCE, LEARN }

data class ManualControlInput(
    val panDeg: Float = ProtocolConfig.SERVO_PAN_NEUTRAL,
    val tiltDeg: Float = ProtocolConfig.SERVO_TILT_NEUTRAL,
    val ttLeft: Float = 0f,
    val ttRight: Float = 0f
)

data class LifecycleSafetyDecision(
    val shouldSendDisarm: Boolean,
    val sanitizedManual: ManualControlInput
)

object ControlSafetyPolicy {

    // Leaving foreground must always stop TT motion and disarm any armed/active brain.
    fun onAppBackgrounded(
        connected: Boolean,
        state: BrainState,
        currentManual: ManualControlInput
    ): LifecycleSafetyDecision {
        val energized = state == BrainState.ARMED ||
            state == BrainState.ACTIVE_DIRECT ||
            state == BrainState.ACTIVE_TRACK ||
            state == BrainState.ACTIVE_SEQUENCE
        return LifecycleSafetyDecision(
            shouldSendDisarm = connected && energized,
            sanitizedManual = currentManual.copy(ttLeft = 0f, ttRight = 0f)
        )
    }

    // Switching away from the Control tab immediately zeroes TT drive commands
    // so manual throttle never stays latched off-screen.
    fun onTabChanged(
        newTab: AppTab,
        currentManual: ManualControlInput
    ): ManualControlInput {
        return if (newTab != AppTab.CONTROL) {
            currentManual.copy(ttLeft = 0f, ttRight = 0f)
        } else {
            currentManual
        }
    }

    fun clampManual(input: ManualControlInput): ManualControlInput {
        return ManualControlInput(
            panDeg = input.panDeg.coerceIn(ProtocolConfig.SERVO_PAN_MIN, ProtocolConfig.SERVO_PAN_MAX),
            tiltDeg = input.tiltDeg.coerceIn(ProtocolConfig.SERVO_TILT_MIN, ProtocolConfig.SERVO_TILT_MAX),
            ttLeft = input.ttLeft.coerceIn(-ProtocolConfig.TT_MAX_INPUT, ProtocolConfig.TT_MAX_INPUT),
            ttRight = input.ttRight.coerceIn(-ProtocolConfig.TT_MAX_INPUT, ProtocolConfig.TT_MAX_INPUT)
        )
    }
}
