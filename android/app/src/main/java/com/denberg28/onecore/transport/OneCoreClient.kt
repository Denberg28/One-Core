package com.denberg28.onecore.transport

import com.denberg28.onecore.protocol.IncomingFrame
import com.denberg28.onecore.protocol.ProtocolCodec
import com.denberg28.onecore.protocol.ProtocolConfig
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.BufferedReader
import java.io.BufferedWriter
import java.io.InputStreamReader
import java.io.OutputStreamWriter
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/* ============================================================================
   Connection — Non-Blocking Local TCP Client (OneCoreClient.kt)
   Connects to ESP32-S3 SoftAP (192.168.4.1:4210) or local simulator without
   blocking UI threads. Enforces bounded timeouts and clean socket teardown.
   ============================================================================ */
class OneCoreClient(
    private val scope: CoroutineScope,
    private val onFrame: (IncomingFrame) -> Unit,
    private val onConnectionChanged: (connected: Boolean, statusMessage: String) -> Unit
) {
    private val connected = AtomicBoolean(false)
    private val seqCounter = AtomicLong(0)
    private val writeLock = Any()

    @Volatile
    private var socket: Socket? = null
    @Volatile
    private var writer: BufferedWriter? = null
    private var readJob: Job? = null

    fun nextSeq(): Long = seqCounter.incrementAndGet()
    fun isConnected(): Boolean = connected.get()

    fun connect(host: String, port: Int, clientId: String, takeover: Boolean = false) {
        disconnect(sendDisarmFirst = false, clientId = clientId)
        seqCounter.set(0)
        onConnectionChanged(false, "Connecting to $host:$port...")

        readJob = scope.launch(Dispatchers.IO) {
            try {
                val sock = Socket()
                sock.tcpNoDelay = true
                sock.connect(InetSocketAddress(host, port), ProtocolConfig.CONNECT_TIMEOUT_MS)
                sock.soTimeout = ProtocolConfig.READ_TIMEOUT_MS

                val out = BufferedWriter(OutputStreamWriter(sock.getOutputStream(), Charsets.UTF_8))
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.UTF_8))

                socket = sock
                writer = out
                connected.set(true)
                onConnectionChanged(true, "Connected to $host:$port")

                // Claim authority cleanly (never auto-arms!)
                val helloType = if (takeover) "takeover" else "hello"
                sendRawSync(ProtocolCodec.buildSimpleCommand(nextSeq(), clientId, helloType))

                while (isActive && connected.get()) {
                    try {
                        val line = reader.readLine() ?: break
                        if (line.isNotBlank()) {
                            onFrame(ProtocolCodec.parseIncoming(line))
                        }
                    } catch (_: java.net.SocketTimeoutException) {
                        // Read timeout is expected when link is quiet; keep polling cleanly.
                    }
                }
            } catch (e: Exception) {
                if (isActive) {
                    onConnectionChanged(false, "Link error: ${e.message ?: "disconnected"}")
                }
            } finally {
                closeSocketQuietly()
                if (connected.getAndSet(false)) {
                    onConnectionChanged(false, "Disconnected")
                }
            }
        }
    }

    fun sendFrame(frame: String) {
        if (!connected.get()) return
        scope.launch(Dispatchers.IO) {
            sendRawSync(frame)
        }
    }

    private fun sendRawSync(frame: String) {
        synchronized(writeLock) {
            try {
                val w = writer ?: return
                w.write(frame)
                w.flush()
            } catch (_: Exception) {
                closeSocketQuietly()
                if (connected.getAndSet(false)) {
                    onConnectionChanged(false, "Write failed — disconnected")
                }
            }
        }
    }

    fun disconnect(sendDisarmFirst: Boolean, clientId: String) {
        val wasConnected = connected.getAndSet(false)
        if (wasConnected && sendDisarmFirst) {
            scope.launch(Dispatchers.IO) {
                sendRawSync(ProtocolCodec.buildSimpleCommand(nextSeq(), clientId, "disarm"))
                closeSocketQuietly()
                withContext(Dispatchers.Main) {
                    onConnectionChanged(false, "Disconnected (safe)")
                }
            }
        } else {
            readJob?.cancel()
            readJob = null
            closeSocketQuietly()
            if (wasConnected) {
                onConnectionChanged(false, "Disconnected")
            }
        }
    }

    private fun closeSocketQuietly() {
        try {
            writer?.close()
        } catch (_: Exception) {
        }
        try {
            socket?.close()
        } catch (_: Exception) {
        }
        writer = null
        socket = null
    }
}
