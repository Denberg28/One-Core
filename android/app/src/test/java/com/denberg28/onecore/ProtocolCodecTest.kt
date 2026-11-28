package com.denberg28.onecore

import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.protocol.Crc16
import com.denberg28.onecore.protocol.IncomingFrame
import com.denberg28.onecore.protocol.ProtocolCodec
import com.denberg28.onecore.protocol.SequenceOp
import com.denberg28.onecore.protocol.SequenceStepModel
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ProtocolCodecTest {

    @Test
    fun crc16MatchesStandardCcittFalseVector() {
        assertEquals(0x29B1, Crc16.compute("123456789".toByteArray(Charsets.UTF_8)))
        assertEquals("29B1", Crc16.computeHex("123456789"))
    }

    @Test
    fun parsesSignedTelemetryAndRejectsCorruptCrc() {
        val rawJson = """{"v":1,"type":"telem","up":1234,"state":"ACTIVE_TRACK","fault":"NONE","auth":"android-1","bv":7.45,"bw":0,"pan":105.5,"tilt":88.0,"se":1,"tl":0.30,"tr":0.25,"me":1,"d":42.5,"il":0.20,"ir":0.30,"ax":0.10,"tk":1,"tc":0.92,"ex":0.01,"ey":-0.01,"ic":2,"if":0.87,"nc":3,"pt":1.20,"tt":-0.50,"gs":1.05,"sa":0,"ss":0,"st":4,"sd":1,"wc":450,"wl":1400}"""
        val signed = ProtocolCodec.signFrame(rawJson)

        val parsed = ProtocolCodec.parseIncoming(signed)
        assertTrue(parsed is IncomingFrame.Telemetry)
        val t = (parsed as IncomingFrame.Telemetry).data
        assertEquals(BrainState.ACTIVE_TRACK, t.state)
        assertEquals(7.45f, t.batteryV, 0.01f)
        assertTrue(t.trackerLocked)
        assertEquals(2, t.intentClass)
        assertEquals(3, t.learnedClasses)

        val corrupted = rawJson + "*0000\n"
        val bad = ProtocolCodec.parseIncoming(corrupted)
        assertTrue(bad is IncomingFrame.Invalid)
    }

    @Test
    fun encodesClampedDirectAndSequenceUploadCommands() {
        val direct = ProtocolCodec.buildDirectCommand(
            seq = 7,
            src = "android-1",
            panDeg = 250f,
            tiltDeg = -10f,
            ttLeft = 1.5f,
            ttRight = -2.0f
        )
        assertTrue(direct.contains("\"pan\":165.0"))
        assertTrue(direct.contains("\"tilt\":25.0"))
        assertTrue(direct.contains("\"left\":0.85"))
        assertTrue(direct.contains("\"right\":-0.85"))
        assertTrue(direct.endsWith("\n"))

        val seqFrame = ProtocolCodec.buildSequenceUploadCommand(
            seq = 8,
            src = "android-1",
            steps = listOf(
                SequenceStepModel(SequenceOp.MOVE_SERVO, 120f, 80f, 3000),
                SequenceStepModel(SequenceOp.WAIT_MS, 500f, 0f, 1000)
            )
        )
        assertTrue(seqFrame.contains("\"steps\":\"1,120.00,80.00,3000;4,500.00,0.00,1000\""))
    }

    @Test
    fun parsesBrainCapsuleAndConvertsToSignedImportCommand() {
        val capsuleJson = """{"v":1,"type":"capsule","cv":1,"gen":2,"orig":"linux","exp":65,"fbt":24,"fbp":24,"lk":1,"pt":1.520,"tt":-0.770,"gs":0.820,"au":120,"cls":"0,10,6,0,0.1400,0.8800,0.1200,0.5000,0.0050,0.0050,0.0050,0.0650,125.0,85.0,0.25","steps":"1,125.00,85.00,2500"}"""
        val signedCapsule = ProtocolCodec.signFrame(capsuleJson)

        val parsed = ProtocolCodec.parseIncoming(signedCapsule)
        assertTrue(parsed is IncomingFrame.Capsule)
        val cap = parsed as IncomingFrame.Capsule
        assertEquals(2, cap.generation)
        assertEquals("linux", cap.originPlatform)

        val importCmd = ProtocolCodec.buildImportCapsuleCommand(12, "android-1", cap.rawSignedFrame, merge = false)
        assertTrue(importCmd != null && importCmd.contains("\"type\":\"import_capsule\"") && importCmd.contains("\"seq\":12"))

        val mergeCmd = ProtocolCodec.buildImportCapsuleCommand(13, "android-1", cap.rawSignedFrame, merge = true)
        assertTrue(mergeCmd != null && mergeCmd.contains("\"type\":\"merge_capsule\"") && mergeCmd.contains("\"seq\":13"))

        // Corrupt capsule must be rejected before transmission
        val bad = ProtocolCodec.buildImportCapsuleCommand(14, "android-1", capsuleJson + "*0000\n")
        assertEquals(null, bad)
    }
}
