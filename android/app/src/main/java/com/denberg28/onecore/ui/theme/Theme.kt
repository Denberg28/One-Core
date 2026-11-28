package com.denberg28.onecore.ui.theme

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/* ============================================================================
   UI — Theme Colors, Spacing, and Typography (Theme.kt)
   Authoritative design tokens for One-Core Android companion.
   Edit colors, padding/gap tokens, or text sizes here; verify contrast in
   both light and dark themes.
   ============================================================================ */

/* UI — Theme colors
   Edit semantic colors below to adjust brand accent and safety status badges.
   SafetyDanger is reserved for E-STOP and FAILSAFE states (high contrast). */
object OneCoreColors {
    val BrandPrimaryDark = Color(0xFF38BDF8)
    val BrandPrimaryLight = Color(0xFF0369A1)
    val SafetySafe = Color(0xFF16A34A)
    val SafetyArmed = Color(0xFFD97706)
    val SafetyDanger = Color(0xFFDC2626)
    val SafetyDangerText = Color(0xFFFFFFFF)
    val SurfaceDark = Color(0xFF0F172A)
    val CardDark = Color(0xFF1E293B)
    val SurfaceLight = Color(0xFFF8FAFC)
    val CardLight = Color(0xFFFFFFFF)
}

/* UI — Spacing
   Padding adds space inside cards/buttons (dp); gap adds space between sibling items. */
object OneCoreSpacing {
    val ScreenPadding = 12.dp
    val CardPadding = 12.dp
    val SectionGap = 10.dp
    val ItemGap = 8.dp
    val ButtonHeight = 44.dp
}

/* UI — Typography
   Controls hierarchy for telemetry readouts, section titles, and action buttons. */
private val OneCoreTypography = Typography(
    titleMedium = TextStyle(fontSize = 16.sp, fontWeight = FontWeight.SemiBold),
    titleSmall = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.SemiBold),
    bodyMedium = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.Normal),
    labelMedium = TextStyle(fontSize = 12.sp, fontWeight = FontWeight.Medium)
)

private val DarkColors = darkColorScheme(
    primary = OneCoreColors.BrandPrimaryDark,
    background = OneCoreColors.SurfaceDark,
    surface = OneCoreColors.SurfaceDark,
    surfaceVariant = OneCoreColors.CardDark,
    error = OneCoreColors.SafetyDanger
)

private val LightColors = lightColorScheme(
    primary = OneCoreColors.BrandPrimaryLight,
    background = OneCoreColors.SurfaceLight,
    surface = OneCoreColors.SurfaceLight,
    surfaceVariant = OneCoreColors.CardLight,
    error = OneCoreColors.SafetyDanger
)

@Composable
fun OneCoreTheme(
    darkTheme: Boolean = isSystemInDarkTheme(),
    content: @Composable () -> Unit
) {
    MaterialTheme(
        colorScheme = if (darkTheme) DarkColors else LightColors,
        typography = OneCoreTypography,
        content = content
    )
}
