package com.denberg28.onecore

import com.denberg28.onecore.protocol.SequenceOp
import com.denberg28.onecore.protocol.SequenceStepModel
import com.denberg28.onecore.storage.LocalProfile
import com.denberg28.onecore.storage.LocalStore
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import kotlin.io.path.createTempDirectory

class LocalStoreTest {

    @Test
    fun roundTripsProfileAndRecoversCleanlyFromCorruptFile() {
        val dir = createTempDirectory("onecore_store_test").toFile()
        try {
            val store = LocalStore(dir)
            val custom = LocalProfile(
                host = "192.168.4.1",
                port = 4210,
                clientId = "tablet-ops",
                intentNames = List(8) { "Custom $it" },
                sequence = listOf(
                    SequenceStepModel(SequenceOp.WAIT_INTENT, 1f, 0.6f, 4000),
                    SequenceStepModel(SequenceOp.MOVE_SERVO, 110f, 85f, 2500)
                )
            )

            assertTrue(store.save(custom))
            val loaded = store.load()
            assertEquals("tablet-ops", loaded.clientId)
            assertEquals("Custom 3", loaded.intentNames[3])
            assertEquals(2, loaded.sequence.size)
            assertEquals(SequenceOp.WAIT_INTENT, loaded.sequence[0].op)

            // Corrupt file on disk -> store must fall back safely without throwing
            File(dir, "one_core_profile_v1.json").writeText("{corrupted-json")
            val recovered = store.load()
            assertEquals("192.168.4.1", recovered.host)
            assertEquals(4, recovered.sequence.size)

            // Portable Brain Capsule local storage round-trip
            val sampleCap = """{"v":1,"type":"capsule","cv":1,"gen":2,"orig":"windows"}*1234"""
            assertTrue(store.saveCapsule(sampleCap))
            assertEquals(sampleCap, store.loadCapsule())
        } finally {
            dir.deleteRecursively()
        }
    }
}
