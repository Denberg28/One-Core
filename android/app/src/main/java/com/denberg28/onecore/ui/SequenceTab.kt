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
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import com.denberg28.onecore.protocol.BrainState
import com.denberg28.onecore.protocol.ProtocolConfig
import com.denberg28.onecore.protocol.SequenceOp
import com.denberg28.onecore.protocol.SequenceStepModel
import com.denberg28.onecore.state.OneCoreUiState
import com.denberg28.onecore.state.OneCoreViewModel
import com.denberg28.onecore.ui.theme.OneCoreSpacing
import java.util.Locale

/* ============================================================================
   UI — Sequential Task Builder & Runner Tab (SequenceTab.kt)
   Builds ordered multi-step sequences saved locally on Android, uploaded to
   ESP32-S3, and executed deterministically with per-step timeouts.
   ============================================================================ */

@Composable
fun SequenceTab(state: OneCoreUiState, viewModel: OneCoreViewModel) {
    val t = state.telemetry
    val isArmed = t.state == BrainState.ARMED ||
        t.state == BrainState.ACTIVE_DIRECT ||
        t.state == BrainState.ACTIVE_TRACK ||
        t.state == BrainState.ACTIVE_SEQUENCE

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.SectionGap)
    ) {
        // Sequence — Execution status & controls
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text(
                    text = "Sequence Engine: " + when {
                        t.seqActive -> "RUNNING (Step ${t.seqStep + 1}/${t.seqTotal})"
                        t.seqDone -> "COMPLETED (${t.seqTotal} steps)"
                        else -> "IDLE (${state.sequence.size} local steps)"
                    },
                    style = MaterialTheme.typography.titleSmall
                )

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = { viewModel.uploadSequence() },
                        enabled = state.connected && state.sequence.isNotEmpty(),
                        modifier = Modifier.weight(1f)
                    ) { Text("Upload") }

                    Button(
                        onClick = { viewModel.startSequence() },
                        enabled = state.connected && isArmed && state.sequence.isNotEmpty(),
                        modifier = Modifier.weight(1f)
                    ) { Text("Start") }

                    OutlinedButton(
                        onClick = { viewModel.stopSequence() },
                        enabled = state.connected && t.seqActive,
                        modifier = Modifier.weight(1f)
                    ) { Text("Stop") }
                }
            }
        }

        // Sequence — Quick step templates
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Text("Add Step (max ${ProtocolConfig.MAX_SEQ_STEPS})", style = MaterialTheme.typography.titleSmall)
                val canAdd = state.sequence.size < ProtocolConfig.MAX_SEQ_STEPS
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = {
                            viewModel.updateSequence(
                                state.sequence + SequenceStepModel(
                                    SequenceOp.MOVE_SERVO, state.manual.panDeg, state.manual.tiltDeg, 3000
                                )
                            )
                        },
                        enabled = canAdd,
                        modifier = Modifier.weight(1f)
                    ) { Text("+ Servo Pose") }

                    OutlinedButton(
                        onClick = {
                            viewModel.updateSequence(
                                state.sequence + SequenceStepModel(SequenceOp.DRIVE_TT, 0.4f, 0.4f, 1200)
                            )
                        },
                        enabled = canAdd,
                        modifier = Modifier.weight(1f)
                    ) { Text("+ TT Drive") }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
                ) {
                    OutlinedButton(
                        onClick = {
                            viewModel.updateSequence(
                                state.sequence + SequenceStepModel(SequenceOp.TRACK_TARGET, 300f, 1f, 6000)
                            )
                        },
                        enabled = canAdd,
                        modifier = Modifier.weight(1f)
                    ) { Text("+ Track Lock") }

                    OutlinedButton(
                        onClick = {
                            viewModel.updateSequence(
                                state.sequence + SequenceStepModel(SequenceOp.WAIT_INTENT, 0f, 0.55f, 8000)
                            )
                        },
                        enabled = canAdd,
                        modifier = Modifier.weight(1f)
                    ) { Text("+ Wait Intent") }
                }
            }
        }

        // Sequence — Current ordered step list
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier.padding(OneCoreSpacing.CardPadding),
                verticalArrangement = Arrangement.spacedBy(OneCoreSpacing.ItemGap)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text("Ordered Steps", style = MaterialTheme.typography.titleSmall)
                    OutlinedButton(
                        onClick = { viewModel.updateSequence(emptyList()) },
                        enabled = state.sequence.isNotEmpty()
                    ) { Text("Clear") }
                }

                state.sequence.forEachIndexed { index, step ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(
                            text = String.format(
                                Locale.US,
                                "%d. %s (%.1f, %.1f) [%dms]",
                                index + 1, step.op.name, step.p1, step.p2, step.timeoutMs
                            ),
                            style = MaterialTheme.typography.bodyMedium,
                            modifier = Modifier.weight(1f)
                        )
                        OutlinedButton(onClick = {
                            viewModel.updateSequence(state.sequence.filterIndexed { i, _ -> i != index })
                        }) { Text("Del") }
                    }
                }
            }
        }
    }
}
