package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.roundToInt

// PokéHub Emu: Typ-Bausteine (QML TypeIcon, TypeChip, EffectRow im Desktop-Fork)

/** Rundes Typ-Symbol aus der Hub-Grafik. Solange sie nicht geladen ist: Kreis in der Typfarbe. */
@Composable
fun TypeIcon(typeId: Int, size: Dp, modifier: Modifier = Modifier) {
    val sheet = LocalTypeSheet.current
    val pos = TYPE_ICONS.getOrNull(typeId)
    if (sheet == null || pos == null) {
        Box(modifier.size(size).clip(CircleShape).background(HubTypeColors.of(typeId)))
        return
    }
    Canvas(modifier.size(size)) {
        // Symbol ist in der Grafik etwa 144 px groß, Mitte laut Tabelle
        val cx = pos[0] * 216f + pos[2]
        val cy = pos[1] * 239f + pos[3]
        val src = 144f
        val left = (cx - src / 2).roundToInt().coerceIn(0, sheet.width - src.toInt())
        val top = (cy - src / 2).roundToInt().coerceIn(0, sheet.height - src.toInt())
        drawImage(
            image = sheet,
            srcOffset = IntOffset(left, top),
            srcSize = IntSize(src.toInt(), src.toInt()),
            dstOffset = IntOffset.Zero,
            dstSize = IntSize(this.size.width.roundToInt(), this.size.height.roundToInt()),
            filterQuality = FilterQuality.High,
        )
    }
}

/**
 * Typ-Plakette: volle Typfarbe mit rundem Symbol, Schrift dunkel auf hellen Typen. Ausgewählt: weißer Ring mit
 * Abstand. Ohne [onClick] reine Anzeige.
 */
@Composable
fun TypeChip(
    typeId: Int,
    text: String,
    modifier: Modifier = Modifier,
    selected: Boolean = false,
    small: Boolean = false,
    onClick: (() -> Unit)? = null,
) {
    val tc = HubTypeColors.of(typeId)
    val pill = RoundedCornerShape(50)
    Row(
        modifier = modifier
            // Auswahl: weißer Ring mit kleinem Abstand außen herum (QML: margins -4, Rand 2). Gezeichnet außerhalb
            // der Plakette, belegt keinen Platz → nichts springt beim Auswählen.
            .drawBehind {
                if (selected) {
                    val inset = 3.dp.toPx()
                    drawRoundRect(
                        color = HubColors.text,
                        topLeft = Offset(-inset, -inset),
                        size = Size(size.width + 2 * inset, size.height + 2 * inset),
                        cornerRadius = CornerRadius(size.height / 2 + inset),
                        style = Stroke(width = 2.dp.toPx()),
                    )
                }
            }
            .height(if (small) 30.dp else 42.dp)
            .clip(pill)
            .background(tc)
            .let { if (onClick != null) it.clickable(onClick = onClick) else it }
            .padding(start = if (small) 4.dp else 5.dp, end = if (small) 11.dp else 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(if (small) 5.dp else 7.dp),
    ) {
        TypeIcon(typeId, if (small) 22.dp else 32.dp)
        Text(
            text = text,
            fontSize = if (small) 12.sp else 13.sp,
            fontWeight = FontWeight.Bold,
            color = onColor(tc),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
    }
}

/** Eine Wirkungsstufe: „×2 Schwach“ und die betroffenen Typen (Typen-Seite, Pokédex). Leere Liste → nichts. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun EffectRow(mult: Double, label: String, list: List<Int>) {
    if (list.isEmpty())
        return
    val types = LocalHubTypes.current
    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        Text(
            text = multText(mult),
            fontSize = 18.sp,
            fontWeight = FontWeight.Black,
            color = multColor(mult),
            modifier = Modifier.width(36.dp).padding(top = 1.dp),
        )
        Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(text = label, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, color = multColor(mult))
            FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                list.forEach { t -> TypeChip(typeId = t, text = types.nameOf(t), small = true) }
            }
        }
    }
}

/** Kleine Plakette um einen Namen (Pokémon mit dieser Typ-Kombination) */
@Composable
fun NamePill(text: String) {
    val shape = RoundedCornerShape(13.dp)
    Text(
        text = text,
        fontSize = 13.sp,
        color = HubColors.text,
        modifier = Modifier
            .clip(shape)
            .background(HubColors.surface)
            .border(1.dp, HubColors.line, shape)
            .padding(horizontal = 10.dp, vertical = 5.dp),
    )
}
