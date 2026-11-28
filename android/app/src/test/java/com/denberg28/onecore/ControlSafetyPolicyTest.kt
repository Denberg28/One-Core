package com.denberg28.onecore

import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.state.AppTab
import com.denberg28.onecore.state.ControlSafetyPolicy
import com.denberg28.onecore.state.ManualControlInput
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ControlSafetyPolicyTest {

    @Test
    fun backgroundingDisarmsActiveBrainAndZeroesMotors() {
        val activeInput = ManualControlInput(panDeg = 110f, tiltDeg = 85f, ttLeft = 0.6f, ttRight = 0.6f)
        val decision = ControlSafetyPolicy.onAppBackgrounded(
            connected = true,
            state = BrainState.ACTIVE_DIRECT,
            currentManual = activeInput
        )
        assertTrue(decision.shouldSendDisarm)
        assertEquals(0f, decision.sanitizedManual.ttLeft, 0.0001f)
        assertEquals(0f, decision.sanitizedManual.ttRight, 0.0001f)

        val idleDecision = ControlSafetyPolicy.onAppBackgrounded(
            connected = true,
            state = BrainState.IDLE_SAFE,
            currentManual = activeInput
        )
        assertFalse(idleDecision.shouldSendDisarm)
    }

    @Test
    fun tabSwitchAwayFromControlZeroesMotorsImmediately() {
        val driving = ManualControlInput(panDeg = 100f, tiltDeg = 90f, ttLeft = 0.5f, ttRight = -0.5f)
        val onSequence = ControlSafetyPolicy.onTabChanged(AppTab.SEQUENCE, driving)
        assertEquals(0f, onSequence.ttLeft, 0.0001f)
        assertEquals(0f, onSequence.ttRight, 0.0001f)
        assertEquals(100f, onSequence.panDeg, 0.0001f)
    }
}
