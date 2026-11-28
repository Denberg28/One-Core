package com.denberg28.onecore.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.protocol.ProtocolConfig
import com.denberg28.onecore.state.OneCoreUiState
import com.denberg28.onecore.state.OneCoreViewModel
import com.denberg28.onecore.ui.theme.OneCoreSpacing
import java.util.Locale

/* ============================================================================
   UI — Direct & Target Tracking Control Tab (ControlTab.kt)
   Provides explicit Arm/Disarm, Direct servo/TT commands, Target Track mode,
   and live sensor + watchdog telemetry readouts.
   ============================================================================ */

@Composable
fun ControlTab(state: OneCoreUiState, viewModel: OneCoreViewModel) {
    val t = state.telemetry
    val isArmedOrActive = t.state == BrainState.ARMED ||
        t.state == BrainState.ACTIVE_DIRECT ||
        t.state == BrainState.ACTIVE_TRACK ||
        t.state == BrainState.ACTIVE_SEQUENCE

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.SectionGap)
    ) {
        // Control — Arm / Disarm / Mode selector
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text("Authority & Mode", style = MaterialTheme.typography.titleSmall)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    Button(
                        onClick = { viewModel.arm() },
                        enabled = state.connected && t.state == BrainState.IDLE_SAFE,
                        modifier = Modifier.weight(1f)
                    ) { Text("ARM") }

                    OutlinedButton(
                        onClick = { viewModel.disarm() },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("DISARM") }

                    OutlinedButton(
                        onClick = { viewModel.connect(takeover = true) },
                        modifier = Modifier.weight(1f)
                    ) { Text("Takeover") }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = { viewModel.setMode("direct") },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Direct Mode") }

                    OutlinedButton(
                        onClick = { viewModel.setMode("track") },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Track Mode") }
                }
            }
        }

        // Control — Servo Pan / Tilt Sliders (bounded to physical limits)
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text("Servo Actuators (50 Hz)", style = MaterialTheme.typography.titleSmall)
                    OutlinedButton(onClick = { viewModel.centerServosAndStopMotors() }) {
                        Text("Center / Stop")
                    }
                }

                Text(
                    String.format(
                        Locale.US,
                        "Pan: cmd %.0f° | actual %.1f° (trim %+.1f°)",
                        state.manual.panDeg, t.panDeg, t.panTrimDeg
                    ),
                    style = MaterialTheme.typography.bodyMedium
                )
                Slider(
                    value = state.manual.panDeg,
                    onValueChange = { viewModel.updateManual(panDeg = it) },
                    valueRange = ProtocolConfig.SERVO_PAN_MIN..ProtocolConfig.SERVO_PAN_MAX,
                    enabled = state.connected && isArmedOrActive
                )

                Text(
                    String.format(
                        Locale.US,
                        "Tilt: cmd %.0f° | actual %.1f° (trim %+.1f°)",
                        state.manual.tiltDeg, t.tiltDeg, t.tiltTrimDeg
                    ),
                    style = MaterialTheme.typography.bodyMedium
                )
                Slider(
                    value = state.manual.tiltDeg,
                    onValueChange = { viewModel.updateManual(tiltDeg = it) },
                    valueRange = ProtocolConfig.SERVO_TILT_MIN..ProtocolConfig.SERVO_TILT_MAX,
                    enabled = state.connected && isArmedOrActive
                )
            }
        }

        // Control — TT Motor Differential Drive Pad (with reversal dead-time interlock downstream)
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text(
                    String.format(
                        Locale.US,
                        "TT Gear Motors | L: %+.2f  R: %+.2f  (%s)",
                        t.ttLeft, t.ttRight, if (t.motorsEnabled) "ACTIVE" else "COAST"
                    ),
                    style = MaterialTheme.typography.titleSmall
                )
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = { viewModel.updateManual(ttLeft = 0.45f, ttRight = 0.45f) },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Forward") }
                    OutlinedButton(
                        onClick = { viewModel.updateManual(ttLeft = 0f, ttRight = 0f) },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Coast Stop") }
                    OutlinedButton(
                        onClick = { viewModel.updateManual(ttLeft = -0.45f, ttRight = -0.45f) },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Reverse") }
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = { viewModel.updateManual(ttLeft = -0.35f, ttRight = 0.35f) },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Turn Left") }
                    OutlinedButton(
                        onClick = { viewModel.updateManual(ttLeft = 0.35f, ttRight = -0.35f) },
                        enabled = state.connected && isArmedOrActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Turn Right") }
                }
            }
        }

        // Tracking — Live Target Lock & Bench Observation Controls
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = "Target Tracker: ${if (t.trackerLocked) "LOCKED" else "SEARCHING"}",
                        style = MaterialTheme.typography.titleSmall
                    )
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text("TT Approach ", style = MaterialTheme.typography.labelMedium)
                        Switch(
                            checked = state.trackApproach,
                            onCheckedChange = { viewModel.setTrackApproach(it) }
                        )
                    }
                }
                Text(
                    String.format(
                        Locale.US,
                        "Err X: %+.2f | Err Y: %+.2f | Conf: %.0f%% | Gain: %.2fx",
                        t.trackerErrX, t.trackerErrY, t.trackerConf * 100f, t.gainScale
                    ),
                    style = MaterialTheme.typography.bodyMedium
                )
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = { viewModel.sendTargetObservation(-0.35f, 0f) },
                        enabled = state.connected && t.state == BrainState.ACTIVE_TRACK,
                        modifier = Modifier.weight(1f)
                    ) { Text("Nudge Left") }
                    OutlinedButton(
                        onClick = { viewModel.sendTargetObservation(0f, 0f) },
                        enabled = state.connected && t.state == BrainState.ACTIVE_TRACK,
                        modifier = Modifier.weight(1f)
                    ) { Text("Center Lock") }
                    OutlinedButton(
                        onClick = { viewModel.sendTargetObservation(0.35f, 0f) },
                        enabled = state.connected && t.state == BrainState.ACTIVE_TRACK,
                        modifier = Modifier.weight(1f)
                    ) { Text("Nudge Right") }
                }
            }
        }

        // Telemetry — Sensors & Watchdogs
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text("Sensors & Watchdogs", style = MaterialTheme.typography.titleSmall)
                Text(
                    String.format(
                        Locale.US,
                        "Range: %.1f cm | IR L: %.2f | IR R: %.2f | Aux: %.2f",
                        t.distanceCm, t.irLeft, t.irRight, t.auxSensor
                    ),
                    style = MaterialTheme.typography.bodyMedium
                )
                Text(
                    text = "Cmd WD: ${t.wdCmdRemainingMs} ms | Link WD: ${t.wdLinkRemainingMs} ms | Fault: ${t.fault}",
                    style = MaterialTheme.typography.labelMedium
                )
            }
        }
    }
}
