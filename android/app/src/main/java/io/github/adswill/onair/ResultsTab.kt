// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

package io.github.adswill.onair

import io.github.adswill.onair.ui.panels.Std
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.ScrollState
import androidx.compose.ui.semantics.Role
import androidx.compose.foundation.clickable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.adswill.onair.model.Demod
import io.github.adswill.onair.model.ResultTable
import io.github.adswill.onair.model.Telemetry
import io.github.adswill.onair.settings.Settings
import io.github.adswill.onair.ui.ReceiverViewModel

/** The active mode's results. FM and the general receiver have a screen of their own on top; every mode gets its cards and tables from the JSON. */
@Composable
fun ResultsTab(vm: ReceiverViewModel, modifier: Modifier = Modifier) {
    val t = vm.telemetry.collectAsStateWithLifecycle().value
    val settings by vm.viewSettings.collectAsStateWithLifecycle()
    if (t == null) Label(stringResource(R.string.results_waiting), modifier.padding(horizontal = 12.dp, vertical = 8.dp))
    else ResultsBody(vm, settings, t, modifier)
}

/** Only the rows on screen are built: a list of hundreds of aircraft or devices costs no more than a short one (it was all of it, three times a second). */
@Composable
private fun ResultsBody(vm: ReceiverViewModel, settings: Settings, t: Telemetry, modifier: Modifier) {
    val p = LocalPalette.current
    var sel by remember { mutableStateOf<String?>(null) }
    val scrolls = remember { HashMap<String, ScrollState>() }   // a table's rows scroll sideways together
    // the modes with positions have the map on a tab of its own (MapPanel); the others show it here
    val mapTabs = if (t.standard in Std.mapped) emptyList() else t.tables.filter { hasPositions(it) }
    LazyColumn(modifier.padding(horizontal = 12.dp), contentPadding = PaddingValues(top = 8.dp, bottom = 16.dp)) {
        if (t.linkNote.isNotEmpty()) item("note") { Text(t.linkNote, Modifier.fillMaxWidth().padding(bottom = 8.dp), color = p.warn, fontFamily = Mono, fontSize = 13.sp) }
        if (t.standard == Telemetry.STD_FM) item("fm") { FmPanel(t) }
        if (t.standard == Telemetry.STD_GENERAL) item("general") { GeneralPanel(vm, settings, t) }
        if (mapTabs.isNotEmpty()) item("map") { PositionMap(mapTabs, sel, { sel = it }, settings.mapConsent, vm::setMapConsent, Modifier.fillMaxWidth().height(300.dp).padding(bottom = 8.dp)) }
        if (t.summary.isNotEmpty()) item("summary") {
            Column(Modifier.padding(bottom = 6.dp)) {
                SectionLabel(stringResource(R.string.mode_summary))
                Text(t.summary, color = p.text, fontFamily = Mono, fontSize = 14.sp)
            }
        }
        // two cards to a row
        itemsIndexed(t.cards.chunked(2), key = { i, _ -> "card$i" }, contentType = { _, _ -> "card" }) { _, pair ->
            Row(Modifier.fillMaxWidth().padding(bottom = 6.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                pair.forEach { Card(it.first, it.second, Modifier.weight(1f)) }
                if (pair.size == 1) Spacer(Modifier.weight(1f))
            }
        }
        // Discord request: the decoded lists (e.g. ISM / IoT devices) can be emptied, as on the desktop
        if (t.tables.isNotEmpty()) item("clear") {
            Text(stringResource(R.string.results_clear), Modifier.clickable(role = Role.Button) { vm.clearResults() }.heightIn(min = LocalSpacing.current.touch).padding(vertical = 12.dp, horizontal = 4.dp), fontWeight = FontWeight.Medium, color = p.accent, fontSize = 13.sp)
        }
        t.tables.forEachIndexed { i, tab ->
            val onMap = mapTabs.any { it === tab }
            resultTable(i, tab, scrolls.getOrPut(tab.name) { ScrollState(0) }, if (onMap) sel else null, if (onMap) { { sel = it } } else null)
        }
        if (t.cards.isEmpty() && t.tables.isEmpty() && t.summary.isEmpty() && t.standard != Telemetry.STD_FM && t.standard != Telemetry.STD_GENERAL) item("none") { Label(stringResource(R.string.results_none)) }
    }
}

private fun colWidth(name: String): Dp = when (name) {
    "Message", "Text", "Info", "Comment", "Meaning", "From > To,Path" -> 260.dp
    "Name", "Callsign", "Registration", "Position" -> 140.dp
    "Pos", "Type" -> 125.dp
    else -> 88.dp
}

private fun LazyListScope.resultTable(no: Int, tab: ResultTable, scroll: ScrollState, selected: String?, onSelect: ((String?) -> Unit)?) {
    // one column (a list of text lines): full width and wrapped, nothing to scroll sideways
    val oneCol = tab.cols.size == 1
    item("t$no", "table") {
        val p = LocalPalette.current
        Column(Modifier.padding(top = 6.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                SectionLabel(tab.name)
                Label(stringResource(R.string.results_rows, tab.rows.size), Modifier.padding(start = 8.dp, top = 6.dp), size = 10)
            }
            Row(Modifier.fillMaxWidth().background(p.panel).then(if (oneCol) Modifier else Modifier.horizontalScroll(scroll)).padding(vertical = 6.dp)) {
                tab.cols.forEach { Text(it, cellModifier(it, oneCol), color = p.accent, fontFamily = Mono, fontSize = 13.sp, fontWeight = FontWeight.Bold, maxLines = 1) }
            }
        }
    }
    itemsIndexed(tab.rows, key = { i, _ -> "t$no.$i" }, contentType = { _, _ -> "row" }) { i, row ->
        val p = LocalPalette.current
        val hit = selected != null && row.firstOrNull() == selected
        Row(Modifier.fillMaxWidth().background(if (hit) p.accent.copy(alpha = 0.3f) else if (i % 2 == 1) p.panel else p.field)
            .then(if (onSelect != null) Modifier.clickable(role = Role.Button) { onSelect(if (hit) null else row.firstOrNull()) } else Modifier)
            .then(if (oneCol) Modifier else Modifier.horizontalScroll(scroll))
            .padding(vertical = 5.dp)) {
            row.forEachIndexed { c, cell ->
                Text(cell, cellModifier(tab.cols.getOrElse(c) { "" }, oneCol), color = p.text, fontFamily = Mono, fontSize = 13.sp, maxLines = if (oneCol) 8 else 2)
            }
        }
    }
}

private fun cellModifier(col: String, oneCol: Boolean): Modifier = if (oneCol) Modifier.fillMaxWidth().padding(horizontal = 6.dp) else Modifier.width(colWidth(col)).padding(horizontal = 6.dp)

@Composable
private fun FmPanel(t: Telemetry) {
    val p = LocalPalette.current
    val fm = t.fm ?: return
    Column(Modifier.fillMaxWidth().background(p.panel).border(1.dp, p.border).padding(12.dp)) {
        Label(stringResource(R.string.fm_station))
        Text(fm.ps.ifBlank { "--------" }, color = p.accent, fontFamily = Mono, fontSize = 26.sp)
        Spacer(Modifier.height(6.dp))
        Label(stringResource(R.string.fm_radiotext))
        Text(fm.rt.ifBlank { "-" }, color = p.text, fontFamily = Mono, fontSize = 13.sp)
        Spacer(Modifier.height(8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Card(stringResource(R.string.fm_rds), stringResource(if (fm.rdsSync) R.string.fm_rds_sync else R.string.fm_rds_none), Modifier.weight(1f))
            Card("Sound", stringResource(if (fm.stereo) R.string.fm_stereo else R.string.fm_mono), Modifier.weight(1f))
            if (fm.pi != 0) Card(stringResource(R.string.fm_pi), "%04X".format(fm.pi), Modifier.weight(1f))
        }
        if (fm.pty.isNotEmpty()) { Spacer(Modifier.height(6.dp)); Label(stringResource(R.string.fm_programme_type) + ": " + fm.pty, color = p.text) }
    }
    Spacer(Modifier.height(8.dp))
}

@Composable
private fun GeneralPanel(vm: ReceiverViewModel, s: Settings, t: Telemetry) {
    val p = LocalPalette.current
    val names = listOf(R.string.demod_nfm, R.string.demod_wfm, R.string.demod_am, R.string.demod_usb, R.string.demod_lsb, R.string.demod_cw)
    Column(Modifier.fillMaxWidth().background(p.panel).border(1.dp, p.border).padding(12.dp)) {
        Dropdown(names.map { stringResource(it) }, s.genDemod.ordinal, { vm.setGeneral(Demod.entries[it], s.genSquelch, s.genSquelchAuto, s.genSquelchDb) }, label = stringResource(R.string.general_demod))
        Spacer(Modifier.height(6.dp))
        CheckRow(stringResource(R.string.general_squelch), s.genSquelch) { vm.setGeneral(s.genDemod, it, s.genSquelchAuto, s.genSquelchDb) }
        if (s.genSquelch) {
            CheckRow(stringResource(R.string.general_squelch_auto), s.genSquelchAuto) { vm.setGeneral(s.genDemod, s.genSquelch, it, s.genSquelchDb) }
            if (!s.genSquelchAuto) {
                var level by remember(s.genSquelchDb) { mutableStateOf(s.genSquelchDb) }
                SliderRow(stringResource(R.string.general_squelch_level), level, -120f..0f, "${level.toInt()}", { level = it }, { vm.setGeneral(s.genDemod, s.genSquelch, s.genSquelchAuto, level) })
            }
        }
        val g = t.general
        if (g != null) {
            Spacer(Modifier.height(6.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Card(stringResource(R.string.general_squelch), stringResource(if (g.squelchOpen) R.string.general_open else R.string.general_closed), Modifier.weight(1f))
                Card(stringResource(R.string.general_level), "%.0f dBFS".format(g.levelDb), Modifier.weight(1f))
                Card(stringResource(R.string.general_audio), "%.0f dBFS".format(g.audioDb), Modifier.weight(1f))
            }
        }
    }
    Spacer(Modifier.height(8.dp))
}
