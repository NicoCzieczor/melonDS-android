package me.magnum.melonds.pokehub.ui

import androidx.annotation.DrawableRes
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.Icon
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import me.magnum.melonds.R

// PokéHub Emu: Bausteine der Seiten, nachgebaut nach den QML-Bausteinen im Desktop-Fork (src/nuzlocke/desktop/qml).

/** „Menüfenster“ wie im Spiel (QML MenuWindow): abgerundete Karte, Einträge untereinander mit feiner Trennlinie. */
@Composable
fun MenuWindow(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    val shape = RoundedCornerShape(HubDims.radius)
    Column(
        modifier = modifier
            .fillMaxWidth()
            .clip(shape)
            .background(HubColors.window)
            .border(1.dp, HubColors.line, shape),
        content = content,
    )
}

/** Ein Eintrag im Menüfenster (QML MenuRow): Symbol im Kreis, Name, kurze Beschreibung, Pfeil. */
@Composable
fun MenuRow(
    @DrawableRes icon: Int,
    title: String,
    description: String,
    showDivider: Boolean,
    onClick: () -> Unit,
) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = HubDims.rowHeight)
                .padding(start = HubDims.pad, end = 10.dp, top = 12.dp, bottom = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            IconCircle(icon = icon, size = 40.dp, iconSize = 22.dp, base = HubColors.window)
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = title,
                    fontSize = 16.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = HubColors.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Text(
                    text = description,
                    fontSize = 13.sp,
                    lineHeight = 17.sp,
                    color = HubColors.muted,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Icon(
                painter = painterResource(R.drawable.pokehub_ic_chevron),
                contentDescription = null,
                tint = Color.Unspecified,
                modifier = Modifier.size(18.dp).alpha(0.6f),
            )
        }
        if (showDivider) {
            // Trennlinie zum nächsten Eintrag, eingerückt bis unter den Text
            Box(
                modifier = Modifier
                    .align(Alignment.BottomStart)
                    .padding(start = HubDims.pad + 44.dp)
                    .fillMaxWidth()
                    .height(1.dp)
                    .background(HubColors.line)
            )
        }
    }
}

/** Symbol auf einem Kreis in leichter Akzentfarbe (deckend gemischt über [base]) */
@Composable
fun IconCircle(@DrawableRes icon: Int, size: androidx.compose.ui.unit.Dp, iconSize: androidx.compose.ui.unit.Dp, base: Color) {
    Box(
        modifier = Modifier
            .size(size)
            .clip(CircleShape)
            .background(HubColors.tint(base, HubColors.accent, 0.14f)),
        contentAlignment = Alignment.Center,
    ) {
        Icon(
            painter = painterResource(icon),
            contentDescription = null,
            tint = Color.Unspecified,
            modifier = Modifier.size(iconSize),
        )
    }
}

/**
 * Karte wie im Hub (.card, QML Card): leichter Verlauf, feiner Rand. [kicker] = kleine Überschrift in Akzentfarbe,
 * [heading]/[sub] = Titel mit Untertitel. Inhalt untereinander mit 12 dp Abstand.
 */
@Composable
fun HubCard(
    modifier: Modifier = Modifier,
    kicker: String = "",
    heading: String = "",
    sub: String = "",
    content: @Composable ColumnScope.() -> Unit,
) {
    val shape = RoundedCornerShape(HubDims.radius)
    Column(
        modifier = modifier
            .fillMaxWidth()
            .clip(shape)
            .background(Brush.verticalGradient(listOf(HubColors.cardTop, HubColors.cardBottom)))
            .border(1.dp, HubColors.line, shape)
            .padding(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        if (kicker.isNotEmpty() || heading.isNotEmpty() || sub.isNotEmpty()) {
            // Kopf: Untertitel steht eng unter Kicker bzw. Titel (QML: topMargin -10), Titel 12 dp unter dem Kicker
            Column {
                if (kicker.isNotEmpty()) {
                    Text(
                        text = kicker.uppercase(),
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Black,
                        letterSpacing = 1.2.sp,
                        color = HubColors.accent,
                    )
                }
                if (heading.isNotEmpty()) {
                    Text(
                        text = heading,
                        fontSize = 16.sp,
                        fontWeight = FontWeight.Bold,
                        color = HubColors.text,
                        modifier = Modifier.padding(top = if (kicker.isNotEmpty()) 12.dp else 0.dp),
                    )
                }
                if (sub.isNotEmpty()) {
                    Text(
                        text = sub,
                        fontSize = 12.sp,
                        color = HubColors.muted,
                        modifier = Modifier.padding(top = if (kicker.isNotEmpty() || heading.isNotEmpty()) 2.dp else 0.dp),
                    )
                }
            }
        }
        content()
    }
}

/** Gestrichelter Rand (QML ShapePath DashLine, Muster 4/3) */
fun Modifier.dashedBorder(color: Color, radius: Dp, width: Dp = 1.dp): Modifier = drawBehind {
    val w = width.toPx()
    drawRoundRect(
        color = color,
        topLeft = Offset(w / 2, w / 2),
        size = Size(size.width - w, size.height - w),
        cornerRadius = CornerRadius(radius.toPx()),
        style = Stroke(width = w, pathEffect = PathEffect.dashPathEffect(floatArrayOf(4.dp.toPx(), 3.dp.toPx()))),
    )
}

/** Abschnitts-Überschrift („MEIN SPIEL“) */
@Composable
fun SectionLabel(text: String) {
    Text(
        text = text.uppercase(),
        fontSize = 13.sp,
        fontWeight = FontWeight.SemiBold,
        letterSpacing = 0.8.sp,
        color = HubColors.muted,
        modifier = Modifier.padding(start = 4.dp, top = 6.dp),
    )
}

@Composable
fun VerticalGap(height: androidx.compose.ui.unit.Dp) = Spacer(Modifier.height(height))

@Composable
fun HorizontalGap(width: androidx.compose.ui.unit.Dp) = Spacer(Modifier.width(width))

// ── JSON aus dem Kern lesen (fehlende Felder → leer statt Absturz) ──────────────────────────────────────────────────

fun JsonObject?.obj(key: String): JsonObject? = this?.get(key) as? JsonObject
fun JsonObject?.arr(key: String): JsonArray? = this?.get(key) as? JsonArray
fun JsonObject?.str(key: String): String = (this?.get(key) as? JsonPrimitive)?.takeIf { it.isString }?.content ?: ""
fun JsonObject?.int(key: String): Int = (this?.get(key) as? JsonPrimitive)?.content?.toDoubleOrNull()?.toInt() ?: 0
fun JsonObject?.bool(key: String): Boolean = (this?.get(key) as? JsonPrimitive)?.content == "true"
fun JsonObject?.dbl(key: String, default: Double = 0.0): Double =
    (this?.get(key) as? JsonPrimitive)?.content?.toDoubleOrNull() ?: default
