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
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import com.denberg28.onecore.state.OneCoreUiState
import com.denberg28.onecore.state.OneCoreViewModel
import com.denberg28.onecore.ui.theme.OneCoreSpacing
import java.util.Locale

/* ============================================================================
   UI — On-Device Learning, Incubation & Brain Capsule Transfer (LearnTab.kt)
   Displays live growth stage (SEED -> SPROUTING -> ADAPTING -> INCUBATED),
   teaches/reinforces intent prototypes, inspects bounded NLMS trim, and
   transfers portable Brain Capsules across ESP32-S3, Android, Windows, Linux.
   ============================================================================ */

@Composable
fun LearnTab(state: OneCoreUiState, viewModel: OneCoreViewModel) {
    val t = state.telemetry
    val detectedLabel = if (t.intentClass in state.intentNames.indices) {
        "${state.intentNames[t.intentClass]} (#${t.intentClass})"
    } else {
        "None / Unknown"
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.SectionGap)
    ) {
        // Incubation — Live growth maturity, generation lineage & cross-platform host
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text(
                    text = "Growth: ${t.incubationStage} (Gen #${t.generation} • ${t.hostPlatform})",
                    style = MaterialTheme.typography.titleSmall
                )
                Text(
                    String.format(
                        Locale.US,
                        "Experience: %d | Verified Acc: %.0f%% | Classes: %d/8",
                        t.experienceSamples, t.intentAccuracy * 100f, t.learnedClasses
                    ),
                    style = MaterialTheme.typography.bodyMedium
                )
                Text("Detected Intent: $detectedLabel", style = MaterialTheme.typography.bodyMedium)
                LinearProgressIndicator(
                    progress = { t.intentConf.coerceIn(0f, 1f) },
                    modifier = Modifier.fillMaxWidth()
                )
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = { viewModel.reinforceIntent(t.intentClass, positive = true) },
                        enabled = state.connected && t.intentClass in 0..7,
                        modifier = Modifier.weight(1f)
                    ) { Text("Confirm Intent") }

                    OutlinedButton(
                        onClick = { viewModel.reinforceIntent(t.intentClass, positive = false) },
                        enabled = state.connected && t.intentClass in 0..7,
                        modifier = Modifier.weight(1f)
                    ) { Text("Mark Incorrect") }
                }
                Text(
                    String.format(
                        Locale.US,
                        "Adaptive NLMS Trim: Pan %+.2f°, Tilt %+.2f° | Gain: %.2fx",
                        t.panTrimDeg, t.tiltTrimDeg, t.gainScale
                    ),
                    style = MaterialTheme.typography.labelMedium
                )
            }
        }

        // Portability — Cross-system Brain Capsule transfer (ESP32-S3 <-> Android <-> Windows <-> Linux)
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text("Brain Capsule Transfer (.ocbrain.json)", style = MaterialTheme.typography.titleSmall)
                Text(state.localCapsuleSummary, style = MaterialTheme.typography.labelMedium)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    Button(
                        onClick = { viewModel.pullCapsuleFromBrain() },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Pull") }

                    OutlinedButton(
                        onClick = { viewModel.pushLocalCapsuleToBrain(merge = true) },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Merge") }

                    OutlinedButton(
                        onClick = { viewModel.pushLocalCapsuleToBrain(merge = false) },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Replace") }
                }
            }
        }

        // Learning — Teach / reinforce intent prototypes from current live sensors
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text("Teach Intent (Current Sensors + Servo Pose)", style = MaterialTheme.typography.titleSmall)
                for (cls in 0 until 4) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(
                            text = "#$cls ${state.intentNames[cls]}",
                            style = MaterialTheme.typography.bodyMedium,
                            modifier = Modifier.weight(1f)
                        )
                        Button(
                            onClick = {
                                viewModel.teachIntent(
                                    classId = cls,
                                    panDeg = state.manual.panDeg,
                                    tiltDeg = state.manual.tiltDeg,
                                    ttSpeed = state.manual.ttLeft
                                )
                            },
                            enabled = state.connected
                        ) { Text("Teach Sample") }
                    }
                }
            }
        }

        // Persistence — Save to ESP32 NVS or reset learned adaptation
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text("Local NVS Persistence & Reset", style = MaterialTheme.typography.titleSmall)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    Button(
                        onClick = { viewModel.saveBrainProfile() },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Save to Host") }

                    OutlinedButton(
                        onClick = { viewModel.resetLearning(resetAll = false) },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Reset Trim") }

                    OutlinedButton(
                        onClick = { viewModel.resetLearning(resetAll = true) },
                        enabled = state.connected,
                        modifier = Modifier.weight(1f)
                    ) { Text("Factory Reset") }
                }
            }
        }
    }
}
