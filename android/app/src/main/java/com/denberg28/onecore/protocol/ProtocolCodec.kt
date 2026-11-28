package com.denberg28.onecore.protocol

import org.json.JSONObject
import java.util.Locale

/* ============================================================================
   Protocol — Frame Codec (ProtocolCodec.kt)
   Encodes versioned NDJSON commands with CRC-16/CCITT-FALSE suffix (*XXXX\n)
   and strictly validates incoming ACK/NACK/TELEM frames before updating UI.
   ============================================================================ */
object ProtocolCodec {

    fun signFrame(jsonPayload: String): String {
        val crc = Crc16.computeHex(jsonPayload)
        return "$jsonPayload*$crc\n"
    }

    fun buildSimpleCommand(seq: Long, src: String, type: String): String {
        val json = """{"v":${ProtocolConfig.PROTO_VERSION},"seq":$seq,"src":"$src","type":"$type"}"""
        return signFrame(json)
    }

    fun buildModeCommand(seq: Long, src: String, mode: String): String {
        val json = """{"v":${ProtocolConfig.PROTO_VERSION},"seq":$seq,"src":"$src","type":"mode","mode":"$mode"}"""
        return signFrame(json)
    }

    fun buildDirectCommand(
        seq: Long,
        src: String,
        panDeg: Float,
        tiltDeg: Float,
        ttLeft: Float,
        ttRight: Float
    ): String {
        val p = panDeg.coerceIn(ProtocolConfig.SERVO_PAN_MIN, ProtocolConfig.SERVO_PAN_MAX)
        val t = tiltDeg.coerceIn(ProtocolConfig.SERVO_TILT_MIN, ProtocolConfig.SERVO_TILT_MAX)
        val l = ttLeft.coerceIn(-ProtocolConfig.TT_MAX_INPUT, ProtocolConfig.TT_MAX_INPUT)
        val r = ttRight.coerceIn(-ProtocolConfig.TT_MAX_INPUT, ProtocolConfig.TT_MAX_INPUT)
        val json = String.format(
            Locale.US,
            """{"v":%d,"seq":%d,"src":"%s","type":"cmd","pan":%.1f,"tilt":%.1f,"left":%.2f,"right":%.2f}""",
            ProtocolConfig.PROTO_VERSION, seq, src, p, t, l, r
        )
        return signFrame(json)
    }

    fun buildTargetCommand(
        seq: Long,
        src: String,
        errX: Float,
        errY: Float,
        distCm: Float,
        confidence: Float,
        approach: Boolean
    ): String {
        val x = errX.coerceIn(-1f, 1f)
        val y = errY.coerceIn(-1f, 1f)
        val c = confidence.coerceIn(0f, 1f)
        val a = if (approach) 1 else 0
        val json = String.format(
            Locale.US,
            """{"v":%d,"seq":%d,"src":"%s","type":"target","x":%.3f,"y":%.3f,"dist":%.1f,"conf":%.2f,"approach":%d}""",
            ProtocolConfig.PROTO_VERSION, seq, src, x, y, distCm, c, a
        )
        return signFrame(json)
    }

    fun buildLearnSampleCommand(
        seq: Long,
        src: String,
        classId: Int,
        panDeg: Float,
        tiltDeg: Float,
        ttSpeed: Float
    ): String {
        val cls = classId.coerceIn(0, 7)
        val p = panDeg.coerceIn(ProtocolConfig.SERVO_PAN_MIN, ProtocolConfig.SERVO_PAN_MAX)
        val t = tiltDeg.coerceIn(ProtocolConfig.SERVO_TILT_MIN, ProtocolConfig.SERVO_TILT_MAX)
        val s = ttSpeed.coerceIn(-ProtocolConfig.TT_MAX_INPUT, ProtocolConfig.TT_MAX_INPUT)
        val json = String.format(
            Locale.US,
            """{"v":%d,"seq":%d,"src":"%s","type":"learn_sample","cls":%d,"use_live":1,"pan":%.1f,"tilt":%.1f,"tt":%.2f}""",
            ProtocolConfig.PROTO_VERSION, seq, src, cls, p, t, s
        )
        return signFrame(json)
    }

    fun buildLearnResetCommand(seq: Long, src: String, resetAll: Boolean): String {
        val flag = if (resetAll) 1 else 0
        val json = """{"v":${ProtocolConfig.PROTO_VERSION},"seq":$seq,"src":"$src","type":"learn_reset","all":$flag}"""
        return signFrame(json)
    }

    fun buildLearnFeedbackCommand(seq: Long, src: String, classId: Int, positive: Boolean): String {
        val cls = classId.coerceIn(0, 7)
        val ok = if (positive) 1 else 0
        val json = """{"v":${ProtocolConfig.PROTO_VERSION},"seq":$seq,"src":"$src","type":"learn_feedback","cls":$cls,"ok":$ok}"""
        return signFrame(json)
    }

    // Portability — Converts a verified local Brain Capsule (.ocbrain.json) into a wire import_capsule or merge_capsule command.
    fun buildImportCapsuleCommand(
        seq: Long,
        src: String,
        signedCapsuleFrame: String,
        merge: Boolean = false
    ): String? {
        val trimmed = signedCapsuleFrame.trim()
        if (trimmed.length < 12 || trimmed.length > ProtocolConfig.MAX_FRAME_LEN) return null
        val starIdx = trimmed.length - 5
        if (trimmed[starIdx] != '*') return null
        val payload = trimmed.substring(0, starIdx)
        val rxCrc = trimmed.substring(starIdx + 1).uppercase(Locale.US)
        if (rxCrc != Crc16.computeHex(payload)) return null

        return try {
            val obj = JSONObject(payload)
            if (obj.optInt("cv", -1) != 1) return null
            obj.put("v", ProtocolConfig.PROTO_VERSION)
            obj.put("seq", seq)
            obj.put("src", src)
            obj.put("type", if (merge) "merge_capsule" else "import_capsule")
            signFrame(obj.toString())
        } catch (_: Exception) {
            null
        }
    }

    fun buildSequenceUploadCommand(
        seq: Long,
        src: String,
        steps: List<SequenceStepModel>
    ): String {
        require(steps.isNotEmpty() && steps.size <= ProtocolConfig.MAX_SEQ_STEPS) {
            "Sequence must have 1..${ProtocolConfig.MAX_SEQ_STEPS} steps"
        }
        val compact = steps.joinToString(";") { s ->
            String.format(Locale.US, "%d,%.2f,%.2f,%d", s.op.wireCode, s.p1, s.p2, s.timeoutMs)
        }
        val json = """{"v":${ProtocolConfig.PROTO_VERSION},"seq":$seq,"src":"$src","type":"seq_upload","steps":"$compact"}"""
        return signFrame(json)
    }

    fun parseIncoming(rawLine: String): IncomingFrame {
        val trimmed = rawLine.trim()
        if (trimmed.length < 7 || trimmed.length > ProtocolConfig.MAX_FRAME_LEN) {
            return IncomingFrame.Invalid("length out of bounds")
        }
        val starIdx = trimmed.length - 5
        if (trimmed[starIdx] != '*') {
            return IncomingFrame.Invalid("missing CRC separator")
        }
        val payload = trimmed.substring(0, starIdx)
        val rxCrc = trimmed.substring(starIdx + 1).uppercase(Locale.US)
        val calcCrc = Crc16.computeHex(payload)
        if (rxCrc != calcCrc) {
            return IncomingFrame.Invalid("CRC mismatch (rx=$rxCrc calc=$calcCrc)")
        }

        return try {
            val obj = JSONObject(payload)
            if (obj.optInt("v", -1) != ProtocolConfig.PROTO_VERSION) {
                return IncomingFrame.Invalid("unsupported protocol version")
            }
            when (obj.optString("type")) {
                "ack" -> IncomingFrame.Ack(
                    reqSeq = obj.optLong("req_seq", 0),
                    cmd = obj.optString("cmd", ""),
                    state = BrainState.fromWire(obj.optString("state", "IDLE_SAFE")),
                    fw = obj.optString("fw", ""),
                    detail = obj.optString("detail", "")
                )

                "nack" -> IncomingFrame.Nack(
                    reqSeq = obj.optLong("req_seq", 0),
                    code = obj.optString("code", "UNKNOWN"),
                    message = obj.optString("msg", "")
                )

                "capsule" -> IncomingFrame.Capsule(
                    rawSignedFrame = "$trimmed\n",
                    generation = obj.optInt("gen", 1),
                    originPlatform = obj.optString("orig", "unknown")
                )

                "telem" -> IncomingFrame.Telemetry(
                    TelemetryModel(
                        uptimeMs = obj.optLong("up", 0),
                        state = BrainState.fromWire(obj.optString("state", "IDLE_SAFE")),
                        fault = obj.optString("fault", "NONE"),
                        authority = obj.optString("auth", ""),
                        batteryV = obj.optDouble("bv", 0.0).toFloat(),
                        batteryWarn = obj.optInt("bw", 0) != 0,
                        panDeg = obj.optDouble("pan", 90.0).toFloat(),
                        tiltDeg = obj.optDouble("tilt", 90.0).toFloat(),
                        servosEnabled = obj.optInt("se", 0) != 0,
                        ttLeft = obj.optDouble("tl", 0.0).toFloat(),
                        ttRight = obj.optDouble("tr", 0.0).toFloat(),
                        motorsEnabled = obj.optInt("me", 0) != 0,
                        distanceCm = obj.optDouble("d", 0.0).toFloat(),
                        irLeft = obj.optDouble("il", 0.0).toFloat(),
                        irRight = obj.optDouble("ir", 0.0).toFloat(),
                        auxSensor = obj.optDouble("ax", 0.0).toFloat(),
                        trackerLocked = obj.optInt("tk", 0) != 0,
                        trackerConf = obj.optDouble("tc", 0.0).toFloat(),
                        trackerErrX = obj.optDouble("ex", 0.0).toFloat(),
                        trackerErrY = obj.optDouble("ey", 0.0).toFloat(),
                        intentClass = obj.optInt("ic", -1),
                        intentConf = obj.optDouble("if", 0.0).toFloat(),
                        learnedClasses = obj.optInt("nc", 0),
                        panTrimDeg = obj.optDouble("pt", 0.0).toFloat(),
                        tiltTrimDeg = obj.optDouble("tt", 0.0).toFloat(),
                        gainScale = obj.optDouble("gs", 1.0).toFloat(),
                        seqActive = obj.optInt("sa", 0) != 0,
                        seqStep = obj.optInt("ss", 0),
                        seqTotal = obj.optInt("st", 0),
                        seqDone = obj.optInt("sd", 0) != 0,
                        wdCmdRemainingMs = obj.optLong("wc", 0),
                        wdLinkRemainingMs = obj.optLong("wl", 0),
                        generation = obj.optInt("gen", 1),
                        incubationStage = obj.optString("stg", "SEED"),
                        experienceSamples = obj.optLong("exp", 0),
                        intentAccuracy = obj.optDouble("acc", 0.0).toFloat(),
                        hostPlatform = obj.optString("plat", "unknown")
                    )
                )

                else -> IncomingFrame.Invalid("unknown message type")
            }
        } catch (e: Exception) {
            IncomingFrame.Invalid("malformed json: ${e.message}")
        }
    }
}
