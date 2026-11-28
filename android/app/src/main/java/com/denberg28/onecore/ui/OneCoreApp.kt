package com.denberg28.onecore.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Tab
import androidx.compose.material3.TabRow
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.state.AppTab
import com.denberg28.onecore.state.OneCoreViewModel
import com.denberg28.onecore.ui.theme.OneCoreColors
import com.denberg28.onecore.ui.theme.OneCoreSpacing
import java.util.Locale

/* ============================================================================
   UI — App Shell & Safety Header (OneCoreApp.kt)
   Always keeps the system state badge, battery readout, and high-contrast
   E-STOP button visible above the active Control / Sequence / Learn tab.
   ============================================================================ */

@Composable
fun OneCoreApp(viewModel: OneCoreViewModel) {
    val state by viewModel.uiState.collectAsState()

    val badgeColor = when (state.telemetry.state) {
        BrainState.FAILSAFE -> OneCoreColors.SafetyDanger
        BrainState.ARMED, BrainState.ACTIVE_DIRECT, BrainState.ACTIVE_TRACK, BrainState.ACTIVE_SEQUENCE ->
            OneCoreColors.SafetyArmed
        BrainState.IDLE_SAFE -> OneCoreColors.SafetySafe
        else -> MaterialTheme.colorScheme.secondary
    }

    Scaffold(
        topBar = {
            Surface(tonalElevation = 4.dp) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(OneCoreSpacing.ScreenPadding),
                    verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    // UI — Header bar: title, state badge, battery voltage, persistent E-STOP
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column {
                            Text("One-Core Brain", style = MaterialTheme.typography.titleMedium)
                            Text(
                                text = String.format(
                                    Locale.US,
                                    "Batt %.2fV %s | FW %s",
                                    state.telemetry.batteryV,
                                    if (state.telemetry.batteryWarn) "LOW!" else "",
                                    state.firmwareVersion
                                ),
                                style = MaterialTheme.typography.labelMedium
                            )
                        }

                        Row(
                            horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(
                                text = state.telemetry.state.name,
                                color = OneCoreColors.SafetyDangerText,
                                fontWeight = FontWeight.Bold,
                                style = MaterialTheme.typography.labelMedium,
                                modifier = Modifier
                                    .background(badgeColor, RoundedCornerShape(6.dp))
                                    .padding(horizontal = 8.dp, vertical = 4.dp)
                            )

                            Button(
                                onClick = { viewModel.estop() },
                                enabled = state.connected,
                                colors = ButtonDefaults.buttonColors(
                                    containerColor = OneCoreColors.SafetyDanger,
                                    contentColor = OneCoreColors.SafetyDangerText
                                )
                            ) {
                                Text("E-STOP", fontWeight = FontWeight.Bold)
                            }
                        }
                    }

                    // Connection — Endpoint bar (ESP32-S3 SoftAP default 192.168.4.1:4210)
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        OutlinedTextField(
                            value = state.host,
                            onValueChange = { viewModel.updateEndpoint(it, state.port) },
                            label = { Text("Host") },
                            singleLine = true,
                            modifier = Modifier.weight(1.4f)
                        )
                        OutlinedTextField(
                            value = state.port,
                            onValueChange = { viewModel.updateEndpoint(state.host, it) },
                            label = { Text("Port") },
                            singleLine = true,
                            modifier = Modifier.weight(0.7f)
                        )
                        if (state.connected) {
                            OutlinedButton(onClick = { viewModel.disconnect() }) {
                                Text("Disconnect")
                            }
                        } else {
                            Button(onClick = { viewModel.connect(takeover = false) }) {
                                Text("Connect")
                            }
                        }
                    }

                    // Diagnostics — Concise status banner (link + latest ACK/NACK/fault)
                    Card(modifier = Modifier.fillMaxWidth()) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 10.dp, vertical = 6.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(
                                text = "${state.connectionMessage} • ${state.lastBanner}",
                                style = MaterialTheme.typography.labelMedium,
                                modifier = Modifier.weight(1f)
                            )
                            if (state.telemetry.state == BrainState.FAILSAFE && state.connected) {
                                OutlinedButton(onClick = { viewModel.clearFault() }) {
                                    Text("Clear Fault")
                                }
                            }
                        }
                    }

                    // UI — Top-level navigation tabs (switching off Control zeroes manual throttle)
                    TabRow(selectedTabIndex = state.activeTab.ordinal) {
                        AppTab.entries.forEach { tab ->
                            Tab(
                                selected = state.activeTab == tab,
                                onClick = { viewModel.selectTab(tab) },
                                text = { Text(tab.name) }
                            )
                        }
                    }
                }
            }
        }
    ) { innerPadding ->
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPadding)
                .padding(horizontal = OneCoreSpacing.ScreenPadding)
        ) {
            Spacer(modifier = Modifier.height(OneCoreSpacing.ItemGap))
            when (state.activeTab) {
                AppTab.CONTROL -> ControlTab(state = state, viewModel = viewModel)
                AppTab.SEQUENCE -> SequenceTab(state = state, viewModel = viewModel)
                AppTab.LEARN -> LearnTab(state = state, viewModel = viewModel)
            }
        }
    }
}
