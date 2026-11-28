package com.denberg28.onecore

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.viewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import com.denberg28.onecore.state.OneCoreViewModel
import com.denberg28.onecore.ui.OneCoreApp
import com.denberg28.onecore.ui.theme.OneCoreTheme

/* ============================================================================
   App Entry — MainActivity (MainActivity.kt)
   Hosts OneCoreApp Compose UI and enforces safe auto-disarm when backgrounded.
   ============================================================================ */
class MainActivity : ComponentActivity() {
    private val viewModel: OneCoreViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        // Safety — Lifecycle observer: backgrounding immediately disarms active motion.
        lifecycle.addObserver(
            LifecycleEventObserver { _, event ->
                if (event == Lifecycle.Event.ON_PAUSE || event == Lifecycle.Event.ON_STOP) {
                    viewModel.onAppBackgrounded()
                }
            }
        )

        setContent {
            OneCoreTheme {
                OneCoreApp(viewModel = viewModel)
            }
        }
    }
}
