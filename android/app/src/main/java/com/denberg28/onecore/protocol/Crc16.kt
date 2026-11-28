package com.denberg28.onecore.protocol

/* ============================================================================
   Protocol — CRC-16/CCITT-FALSE (Crc16.kt)
   Poly 0x1021, Init 0xFFFF. Must match firmware protocol.cpp crc16Ccitt().
   Standard check vector: compute("123456789") == 0x29B1.
   ============================================================================ */
object Crc16 {
    fun compute(bytes: ByteArray): Int {
        var crc = 0xFFFF
        for (b in bytes) {
            crc = crc xor ((b.toInt() and 0xFF) shl 8)
            for (bit in 0 until 8) {
                crc = if ((crc and 0x8000) != 0) {
                    ((crc shl 1) xor 0x1021) and 0xFFFF
                } else {
                    (crc shl 1) and 0xFFFF
                }
            }
        }
        return crc and 0xFFFF
    }

    fun computeHex(payload: String): String {
        val value = compute(payload.toByteArray(Charsets.UTF_8))
        return String.format("%04X", value)
    }
}
