package com.vipin.livevoice

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.hardware.usb.UsbManager
import android.media.*
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

object NativeAudio {
    init { System.loadLibrary("livevoice") }
    external fun start(inId: Int, outId: Int, low: Boolean): String
    external fun stop()
    external fun set(values: FloatArray, mute: Boolean)
    external fun stats(): FloatArray
    external fun record(on: Boolean)
    external fun drain(out: ShortArray): Int
}

private val usbIn = setOf(AudioDeviceInfo.TYPE_USB_DEVICE, AudioDeviceInfo.TYPE_USB_HEADSET)
private val wiredOut = usbIn + setOf(AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
    AudioDeviceInfo.TYPE_WIRED_HEADSET, AudioDeviceInfo.TYPE_LINE_ANALOG,
    AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, AudioDeviceInfo.TYPE_BUILTIN_SPEAKER)
private val effects = listOf("Normal", "Deep", "Child", "Robot", "Echo")
private val bands = listOf("31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k")

// hpfHz, gateDb, compDb, makeupDb, then 10 EQ bands
private val presets = linkedMapOf(
    "Classroom Clear" to listOf(90, -50, -20, 4, -6, -4, -2, -2, 0, 1, 3, 3, 1, 0),
    "Large Room" to listOf(120, -48, -22, 5, -9, -6, -4, -3, 0, 2, 4, 3, 0, -2),
    "Outdoor" to listOf(140, -45, -22, 6, -12, -8, -4, -2, 0, 2, 4, 4, 1, 0),
    "Soft Voice" to listOf(90, -58, -28, 8, -6, -3, 0, 0, 1, 1, 2, 2, 1, 0),
    "Deep Voice" to listOf(60, -50, -20, 4, 0, 3, 5, 3, 0, 0, 1, 1, 0, 0),
    "Flat" to listOf(60, -55, -18, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0))

class MainActivity : ComponentActivity() {
    private var inputs by mutableStateOf(listOf<AudioDeviceInfo>())
    private var outputs by mutableStateOf(listOf<AudioDeviceInfo>())
    private var inDev by mutableStateOf<AudioDeviceInfo?>(null)
    private var outDev by mutableStateOf<AudioDeviceInfo?>(null)
    private var on by mutableStateOf(false)
    private var mute by mutableStateOf(false)
    private var low by mutableStateOf(true)
    private var preset by mutableStateOf("Classroom Clear")
    private var status by mutableStateOf("Connect the USB receiver and wired speaker.")
    private val v = mutableStateListOf(0f, -20f, 1f, 90f, 1f, -50f, 1f, 1f, -20f, 4f,
        -6f, -4f, -2f, -2f, 0f, 1f, 3f, 3f, 1f, 0f,
        0f, 0f, 0f, 1f)
    private var saved by mutableStateOf(listOf<String>())
    private val am by lazy { getSystemService(AudioManager::class.java) }
    private val recorder by lazy { Recorder(applicationContext) }
    private val store by lazy { getSharedPreferences("voice", 0) }
    private val focus: AudioFocusRequest by lazy {
        AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setOnAudioFocusChangeListener { change: Int ->
                if (change < 0 && on) stopMic("Stopped: a call or another app took audio.")
            }.build()
    }
    private val permission = registerForActivityResult(ActivityResultContracts.RequestPermission()) { granted: Boolean ->
        if (granted) startMic()
        if (!granted) { status = "Microphone permission is required. Allow it in Settings." }
    }
    private val devices = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(d: Array<out AudioDeviceInfo>) = refresh()
        override fun onAudioDevicesRemoved(d: Array<out AudioDeviceInfo>) = refresh()
    }

    private fun push() { if (on) NativeAudio.set(v.toFloatArray(), mute) }

    private fun change(i: Int, x: Float) {
        v[i] = x
        store.edit().putFloat("v$i", x).apply()
        push()
    }

    private fun usePreset(name: String) {
        val p = presets.getValue(name)
        preset = name
        listOf(3, 5, 8, 9).forEachIndexed { k, i -> change(i, p[k].toFloat()) }
        for (b in 0 until 10) change(10 + b, p[4 + b].toFloat())
        listOf(2, 4, 6, 7).forEach { change(it, 1f) }
    }

    private fun refresh() {
        inputs = am.getDevices(AudioManager.GET_DEVICES_INPUTS).filter { it.type in usbIn }
        outputs = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS).filter { it.type in wiredOut }
        val lost = on && (inputs.none { it.id == inDev?.id } || outputs.none { it.id == outDev?.id })
        if (lost) stopMic("Device disconnected. Reconnect and press MIC ON.")
        inDev = inputs.firstOrNull { it.id == inDev?.id } ?: inputs.firstOrNull()
        // Order: chosen device, then AUX/wired, then the phone speaker. Bluetooth and USB are chosen by hand.
        val speaker = AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
        val wired = outputs.firstOrNull {
            it.type !in usbIn && it.type != AudioDeviceInfo.TYPE_BLUETOOTH_A2DP && it.type != speaker }
        val kept = outputs.firstOrNull { it.id == outDev?.id }
        outDev = if (kept == null || (!on && kept.type == speaker && wired != null))
            wired ?: outputs.firstOrNull { it.type == speaker } else kept
    }

    private fun startMic() {
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            permission.launch(Manifest.permission.RECORD_AUDIO); return
        }
        val i = inDev
        val o = outDev
        if (i == null) { stopMic("USB microphone not detected. The phone mic is never used."); return }
        if (o == null) { stopMic("No output. Plug in AUX, or choose Bluetooth in Devices."); return }
        if (am.requestAudioFocus(focus) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            stopMic("Audio is busy. End the call and retry."); return
        }
        recorder.stop()
        val error = NativeAudio.start(i.id, o.id, low)
        if (error.isNotEmpty()) { stopMic(error); return }
        on = true
        status = if (o.type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP) "LIVE on Bluetooth: expect delay" else "LIVE"
        startForegroundService(Intent(this, MicService::class.java))
        push()
    }

    private fun stopMic(why: String = "Mic off") {
        recorder.stop()
        NativeAudio.stop()
        am.abandonAudioFocusRequest(focus)
        on = false
        status = why
        stopService(Intent(this, MicService::class.java))
    }

    override fun onStart() { super.onStart(); refresh() }

    override fun onDestroy() {
        if (on) stopMic()
        am.unregisterAudioDeviceCallback(devices)
        super.onDestroy()
    }

    private fun loadNames() { saved = store.all.keys.filter { it.startsWith("p_") }.map { it.drop(2) }.sorted() }

    private fun savePreset(name: String) {
        store.edit().putString("p_$name", v.drop(2).joinToString(",")).apply()
        preset = name
        loadNames()
    }

    private fun loadPreset(name: String) {
        val p = store.getString("p_$name", null)?.split(",")?.mapNotNull { it.toFloatOrNull() } ?: return
        p.take(v.size - 2).forEachIndexed { i, x -> change(i + 2, x) }
        preset = name
    }

    private fun deletePreset(name: String) { store.edit().remove("p_$name").apply(); loadNames() }

    override fun onCreate(saved: Bundle?) {
        super.onCreate(saved)
        am.registerAudioDeviceCallback(devices, null)
        loadNames()
        if (Build.VERSION.SDK_INT >= 33) requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1)
        for (i in v.indices) v[i] = store.getFloat("v$i", v[i])
        v[1] = minOf(v[1], -20f) // always start quietly to avoid feedback
        val colors = darkColorScheme(primary = Color(0xFF4DD0E1), background = Color(0xFF0E1116),
            surface = Color(0xFF0E1116))
        setContent { MaterialTheme(colorScheme = colors) { Surface(Modifier.fillMaxSize()) { Screen() } } }
    }

    @Composable
    private fun Screen() {
        var tab by remember { mutableStateOf(0) }
        var s by remember { mutableStateOf(FloatArray(7)) }
        var source by remember { mutableStateOf("") }
        LaunchedEffect(on) {
            s = FloatArray(7); source = ""
            var wrong = 0
            while (on) {
                delay(100)
                s = NativeAudio.stats()
                val used = am.activeRecordingConfigurations.mapNotNull { it.audioDevice }
                val ok = used.any { it.id == inDev?.id }
                source = if (ok) "USB mic confirmed by Android" else "USB mic not yet confirmed"
                wrong = if (used.isNotEmpty() && !ok) wrong + 1 else 0
                if (s[2] == 0f) stopMic("Audio stream stopped. Check devices and retry.")
                if (wrong > 10) stopMic("Android switched away from the USB mic. Stopped.")
            }
        }
        Column(Modifier.safeDrawingPadding().padding(16.dp)) {
            Text("VIPIN'S LIVE VOICE", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold)
            Text("PROFESSIONAL AUDIO STUDIO", color = MaterialTheme.colorScheme.primary)
            Text(status)
            TabRow(selectedTabIndex = tab) {
                listOf("Live", "Sound", "FX", "Devices").forEachIndexed { i, n ->
                    Tab(selected = tab == i, onClick = { tab = i }, text = { Text(n) })
                }
            }
            Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(top = 8.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (tab == 0) Live(s, source)
                if (tab == 1) Sound()
                if (tab == 2) Fx()
                if (tab == 3) Devices()
            }
            Button({ if (on) stopMic() else startMic() }, Modifier.fillMaxWidth().height(64.dp),
                colors = ButtonDefaults.buttonColors(containerColor = if (on) Color(0xFFE53935) else Color(0xFF2E7D32),
                    contentColor = Color.White)) { Text(if (on) "MIC OFF" else "MIC ON") }
        }
    }

    @Composable
    private fun Live(s: FloatArray, source: String) {
        Toggle("Mute speaker (recording continues)", mute) { mute = it; push() }
        OutlinedButton({ if (recorder.active) recorder.stop() else recorder.start(s[3].toInt()) },
            Modifier.fillMaxWidth(), enabled = on && s[3] > 0f) {
            Text(if (recorder.active) "STOP RECORDING" else "RECORD VOICE")
        }
        if (recorder.message.isNotEmpty()) Text(recorder.message)
        Control("Output volume (dB)", 1, -40f..0f)
        Control("Mic gain (dB)", 0, -12f..24f)
        Meter("Input level", s[0])
        Meter("Output level", s[1])
        if (s[0] >= 0.98f) Text("Input too loud: lower the mic volume", color = Color(0xFFFF5252))
        if (on) {
            Text(source)
            Text("${s[3].toInt()} Hz, buffer ${s[6].toInt()} frames, dropouts ${s[5].toInt()}")
            Text("Estimated output latency: ${if (s[4] < 0) "unavailable" else "${s[4].toInt()} ms"}")
        }
    }

    @Composable
    private fun Sound() {
        Text("Preset: $preset")
        presets.keys.chunked(2).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                row.forEach { n -> OutlinedButton({ usePreset(n) }, Modifier.weight(1f)) { Text(n) } }
            }
        }
        Toggle("High-pass filter", v[2] > 0.5f) { change(2, if (it) 1f else 0f) }
        Control("Cutoff (Hz)", 3, 50f..200f)
        Toggle("Noise gate", v[4] > 0.5f) { change(4, if (it) 1f else 0f) }
        Control("Gate threshold (dB)", 5, -70f..-30f)
        Toggle("Compressor", v[7] > 0.5f) { change(7, if (it) 1f else 0f) }
        Control("Compressor threshold (dB)", 8, -40f..0f)
        Control("Makeup gain (dB)", 9, 0f..12f)
        Toggle("10-band equalizer", v[6] > 0.5f) { change(6, if (it) 1f else 0f) }
        var name by remember { mutableStateOf("") }
        OutlinedTextField(name, { name = it }, label = { Text("Custom preset name") }, singleLine = true)
        Button({ savePreset(name.trim()) }, enabled = name.isNotBlank()) { Text("Save preset") }
        saved.forEach { n ->
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton({ loadPreset(n) }, Modifier.weight(1f)) { Text(n) }
                TextButton({ deletePreset(n) }) { Text("Delete") }
            }
        }
        bands.forEachIndexed { b, n -> Control("$n Hz (dB)", 10 + b, -12f..12f) }
    }

    @Composable
    private fun Fx() {
        Toggle("Noise reduction", v[20] > 0.5f) { change(20, if (it) 1f else 0f) }
        Toggle("Feedback suppression", v[21] > 0.5f) { change(21, if (it) 1f else 0f) }
        Text("Voice effect: ${effects[v[22].toInt().coerceIn(0, 4)]}")
        effects.forEachIndexed { i, n ->
            OutlinedButton({ change(22, i.toFloat()) }, Modifier.fillMaxWidth()) { Text(n) }
        }
        Control("Effect mix (0 to 1)", 23, 0f..1f)
    }

    @Composable
    private fun Devices() {
        Text(if (inputs.isEmpty()) "USB microphone: NOT DETECTED" else "USB microphone: DETECTED")
        Picker("Input", inputs, inDev) { inDev = it }
        Picker("Output", outputs, outDev) { outDev = it }
        OutlinedButton({ refresh() }) { Text("Refresh devices") }
        Toggle("Low latency (off = stable)", low) { low = it; if (on) startMic() }
        val usb = getSystemService(UsbManager::class.java).deviceList.values
            .joinToString { it.productName ?: "${it.vendorId}:${it.productId}" }
        Text("USB hardware seen: ${usb.ifEmpty { "none" }}")
        Text("Keep the mic behind the speakers and raise volume slowly to avoid howling.")
        Text("Developer: Professor Vipin Vishwakarma")
    }

    @Composable
    private fun Control(label: String, i: Int, range: ClosedFloatingPointRange<Float>) {
        Text("$label: ${if (range.endInclusive <= 1f) "%.1f".format(v[i]) else v[i].toInt().toString()}")
        Slider(v[i], { change(i, it) }, valueRange = range)
    }

    @Composable
    private fun Meter(label: String, level: Float) {
        Text(label)
        LinearProgressIndicator({ level.coerceIn(0f, 1f) }, Modifier.fillMaxWidth().height(10.dp))
    }

    @Composable
    private fun Toggle(label: String, value: Boolean, changed: (Boolean) -> Unit) {
        Row { Switch(value, changed); Spacer(Modifier.width(8.dp)); Text(label) }
    }

    @Composable
    private fun Picker(label: String, list: List<AudioDeviceInfo>, chosen: AudioDeviceInfo?, pick: (AudioDeviceInfo) -> Unit) {
        var open by remember { mutableStateOf(false) }
        fun name(d: AudioDeviceInfo): String {
            val kind = when (d.type) {
                in usbIn -> "USB"
                AudioDeviceInfo.TYPE_BLUETOOTH_A2DP -> "Bluetooth"
                AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "phone speaker"
                else -> "wired"
            }
            return "${d.productName} ($kind)"
        }
        Box {
            OutlinedButton({ open = true }, Modifier.fillMaxWidth(), enabled = !on) {
                Text("$label: ${chosen?.let { name(it) } ?: "not selected"}")
            }
            DropdownMenu(open, { open = false }) {
                list.forEach { d -> DropdownMenuItem({ Text(name(d)) }, { pick(d); open = false }) }
            }
        }
    }
}
