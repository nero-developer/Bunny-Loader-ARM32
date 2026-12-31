package dev.bunnyloader.ui.settings

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import dev.bunnyloader.Arm32Sodium
import dev.bunnyloader.localization.tr
import dev.bunnyloader.ui.pixel.*
import dev.bunnyloader.ui.theme.Bl
import dev.bunnyloader.ui.theme.Ts
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

@Composable
internal fun SodiumOptions() {
    val ctx = LocalContext.current
    val prefs = remember(ctx) { ctx.getSharedPreferences("settings", 0) }
    val screen = remember(ctx) {
        val wm = ctx.getSystemService(android.content.Context.WINDOW_SERVICE) as android.view.WindowManager
        android.graphics.Point().also { wm.defaultDisplay.getRealSize(it) }
    }
    val width = maxOf(screen.x, screen.y)
    val height = minOf(screen.x, screen.y)
    var scale by remember { mutableIntStateOf(prefs.getInt(Arm32Sodium.SCALE, if (prefs.getBoolean("sodiumFast", false)) 50 else 75)) }
    val mali by produceState(false) {
        value = withContext(Dispatchers.Default) { Arm32Sodium.maliGpu }
    }
    var quality by remember { mutableIntStateOf(prefs.getInt(Arm32Sodium.QUALITY, 0)) }
    var preview by remember { mutableIntStateOf(scale) }
    var pending by remember { mutableStateOf<Pair<Int, Int>?>(null) }
    var chooseQuality by remember { mutableStateOf(false) }
    val (x, y) = Arm32Sodium.resolution(width, height, quality, preview)
    fun applyResolution(cap: Int, percent: Int) {
        scale = percent
        preview = percent
        quality = cap
        prefs.edit().putInt(Arm32Sodium.SCALE, scale).putInt(Arm32Sodium.QUALITY, quality).apply()
    }
    fun request(cap: Int, percent: Int) {
        if (Arm32Sodium.resolution(width, height, cap, percent).second < 480) pending = cap to percent
        else applyResolution(cap, percent)
    }
    @Composable
    fun toggle(key: String, title: String, description: String) {
        var active by remember(key) { mutableStateOf(prefs.getBoolean(key, false)) }
        Setting(title, description, active) {
            active = it
            prefs.edit().putBoolean(key, it).apply()
        }
    }
    SectionTitle("ARM32 Sodium")
    SettingsGroup(
        {
            Column(Modifier.fillMaxWidth().padding(12.dp)) {
                PixelText(tr("SodiumScale") + " · $preview%  ($x × $y)", size = Ts.Item)
                androidx.compose.material3.Slider(
                    value = preview.toFloat(),
                    onValueChange = {
                        preview = (it / 5f + 0.5f).toInt() * 5
                    },
                    onValueChangeFinished = { request(quality, preview) },
                    valueRange = 25f..100f, steps = 14,
                )
                val label = if (quality == 0) tr("SodiumNative") else "${quality}p"
                PixelButton(tr("SodiumQuality") + " · " + label, { chooseQuality = true },
                    Modifier.fillMaxWidth(), fontSize = Ts.Body)
                PixelText(tr("SodiumStack"), size = Ts.Small, color = if (y < 480) Bl.Bad else Bl.TextFaint)
            }
        },
        { toggle(Arm32Sodium.UNCAP, tr("SodiumUncap"), tr("SodiumUncapInfo")) },
    )
    if (mali) {
        SettingsGroup({ toggle(Arm32Sodium.MALI, tr("SodiumMali"), tr("SodiumMaliInfo")) })
    }
    if (chooseQuality) {
        PixelDialog(tr("SodiumQuality"), { chooseQuality = false }) {
            Column(Modifier.heightIn(max = 340.dp).verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(6.dp)) {
                for (cap in listOf(0, 1080, 900, 720, 600, 520, 480).filter { it <= height }) {
                    PixelButton(if (cap == 0) tr("SodiumNative") else "${cap}p", {
                        chooseQuality = false
                        request(cap, scale)
                    }, Modifier.fillMaxWidth(), fontSize = Ts.Body)
                }
            }
        }
    }
    pending?.let { (cap, percent) ->
        val size = Arm32Sodium.resolution(width, height, cap, percent)
        val cancel = { preview = scale; pending = null }
        PixelDialog("${size.first} × ${size.second}", cancel) {
            PixelText(tr("SodiumLow"), size = Ts.Body, color = Bl.Bad)
            PixelButton("OK", { applyResolution(cap, percent); pending = null }, Modifier.fillMaxWidth())
            PixelButton(tr("Cancel"), cancel, Modifier.fillMaxWidth())
        }
    }
}
