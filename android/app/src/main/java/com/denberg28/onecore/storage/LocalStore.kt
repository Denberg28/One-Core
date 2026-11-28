package com.denberg28.onecore.storage

import com.denberg28.onecore.protocol.ProtocolConfig
import com.denberg28.onecore.protocol.SequenceOp
import com.denberg28.onecore.protocol.SequenceStepModel
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/* ============================================================================
   Data — Local-Only Profile & Sequence Storage (LocalStore.kt)
   Persists connection host/port, intent class names, and user sequences into
   app-private JSON files. Falls back cleanly to defaults if corrupted.
   ============================================================================ */

data class LocalProfile(
    val host: String = ProtocolConfig.DEFAULT_HOST,
    val port: Int = ProtocolConfig.DEFAULT_PORT,
    val clientId: String = "android-1",
    val intentNames: List<String> = defaultIntentNames(),
    val sequence: List<SequenceStepModel> = defaultSequence()
) {
    companion object {
        fun defaultIntentNames(): List<String> = listOf(
            "Target Left",
            "Target Right",
            "Close Hold",
            "Sweep Scan",
            "Intent 4",
            "Intent 5",
            "Intent 6",
            "Intent 7"
        )

        fun defaultSequence(): List<SequenceStepModel> = listOf(
            SequenceStepModel(SequenceOp.MOVE_SERVO, 60f, 90f, 3000),
            SequenceStepModel(SequenceOp.WAIT_MS, 400f, 0f, 1000),
            SequenceStepModel(SequenceOp.MOVE_SERVO, 120f, 90f, 3000),
            SequenceStepModel(SequenceOp.MOVE_SERVO, 90f, 90f, 3000)
        )
    }
}

class LocalStore(private val storageDir: File) {
    private val profileFile: File
        get() = File(storageDir, "one_core_profile_v1.json")

    fun load(): LocalProfile {
        return try {
            if (!profileFile.exists()) return LocalProfile()
            val obj = JSONObject(profileFile.readText(Charsets.UTF_8))
            val host = obj.optString("host", ProtocolConfig.DEFAULT_HOST)
            val port = obj.optInt("port", ProtocolConfig.DEFAULT_PORT).coerceIn(1, 65535)
            val clientId = obj.optString("clientId", "android-1").ifBlank { "android-1" }

            val namesArr = obj.optJSONArray("intentNames")
            val names = if (namesArr != null && namesArr.length() == 8) {
                List(8) { idx -> namesArr.optString(idx, "Intent $idx") }
            } else {
                LocalProfile.defaultIntentNames()
            }

            val seqArr = obj.optJSONArray("sequence")
            val steps = mutableListOf<SequenceStepModel>()
            if (seqArr != null) {
                for (i in 0 until seqArr.length().coerceAtMost(ProtocolConfig.MAX_SEQ_STEPS)) {
                    val s = seqArr.optJSONObject(i) ?: continue
                    steps.add(
                        SequenceStepModel(
                            op = SequenceOp.fromWire(s.optInt("op", SequenceOp.WAIT_MS.wireCode)),
                            p1 = s.optDouble("p1", 0.0).toFloat(),
                            p2 = s.optDouble("p2", 0.0).toFloat(),
                            timeoutMs = s.optInt("timeoutMs", 5000).coerceIn(100, 60000)
                        )
                    )
                }
            }

            LocalProfile(
                host = host,
                port = port,
                clientId = clientId,
                intentNames = names,
                sequence = steps.ifEmpty { LocalProfile.defaultSequence() }
            )
        } catch (_: Exception) {
            LocalProfile()
        }
    }

    fun save(profile: LocalProfile): Boolean {
        return try {
            if (!storageDir.exists()) storageDir.mkdirs()
            val root = JSONObject().apply {
                put("schema", 1)
                put("host", profile.host)
                put("port", profile.port)
                put("clientId", profile.clientId)
                put("intentNames", JSONArray(profile.intentNames))
                val seqArr = JSONArray()
                profile.sequence.take(ProtocolConfig.MAX_SEQ_STEPS).forEach { step ->
                    seqArr.put(
                        JSONObject().apply {
                            put("op", step.op.wireCode)
                            put("p1", step.p1.toDouble())
                            put("p2", step.p2.toDouble())
                            put("timeoutMs", step.timeoutMs)
                        }
                    )
                }
                put("sequence", seqArr)
            }
            // Write atomically via temp file to protect local data from partial writes.
            val tmp = File(storageDir, "one_core_profile_v1.tmp")
            tmp.writeText(root.toString(2), Charsets.UTF_8)
            tmp.renameTo(profileFile)
        } catch (_: Exception) {
            false
        }
    }

    private val capsuleFile: File
        get() = File(storageDir, "one_core_capsule_v1.ocbrain.json")

    fun saveCapsule(rawSignedCapsule: String): Boolean {
        return try {
            if (!storageDir.exists()) storageDir.mkdirs()
            val tmp = File(storageDir, "one_core_capsule_v1.tmp")
            tmp.writeText(rawSignedCapsule, Charsets.UTF_8)
            tmp.renameTo(capsuleFile)
        } catch (_: Exception) {
            false
        }
    }

    fun loadCapsule(): String? {
        return try {
            if (!capsuleFile.exists()) return null
            capsuleFile.readText(Charsets.UTF_8).trim().ifBlank { null }
        } catch (_: Exception) {
            null
        }
    }
}
