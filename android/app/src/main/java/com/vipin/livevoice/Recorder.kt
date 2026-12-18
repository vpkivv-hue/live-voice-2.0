package com.vipin.livevoice

import android.content.ContentValues
import android.content.Context
import android.net.Uri
import android.os.*
import android.provider.MediaStore
import androidx.compose.runtime.*
import java.io.File
import java.io.FileOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

// Writes the processed voice to a 16-bit mono WAV. Used only from the main thread.
class Recorder(private val context: Context) {
    var active by mutableStateOf(false)
        private set
    var message by mutableStateOf("")
        private set
    private val handler = Handler(Looper.getMainLooper())
    private var file: ParcelFileDescriptor? = null
    private var out: FileOutputStream? = null
    private var uri: Uri? = null
    private var rate = 48000
    private var bytes = 0
    private val chunk = ShortArray(8192)
    private val tick = object : Runnable {
        override fun run() {
            if (!active) return
            drain()
            if (active && NativeAudio.stats()[2] == 0f) stop()
            if (active) handler.postDelayed(this, 100)
        }
    }

    fun start(sampleRate: Int) {
        val name = "voice_${System.currentTimeMillis()}.wav"
        try {
            rate = sampleRate
            bytes = 0
            if (Build.VERSION.SDK_INT >= 29) {
                val values = ContentValues().apply {
                    put(MediaStore.MediaColumns.DISPLAY_NAME, name)
                    put(MediaStore.MediaColumns.MIME_TYPE, "audio/wav")
                    put(MediaStore.MediaColumns.RELATIVE_PATH, "Music/VipinLiveVoice")
                    put(MediaStore.MediaColumns.IS_PENDING, 1)
                }
                uri = context.contentResolver.insert(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, values)
                file = context.contentResolver.openFileDescriptor(uri!!, "rw")
            } else {
                file = ParcelFileDescriptor.open(File(context.getExternalFilesDir(null), name),
                    ParcelFileDescriptor.MODE_READ_WRITE or ParcelFileDescriptor.MODE_CREATE)
            }
            out = FileOutputStream(file!!.fileDescriptor)
            out!!.write(header())
            active = true
            message = "Recording: $name"
            NativeAudio.record(true)
            handler.postDelayed(tick, 100)
        } catch (e: Exception) {
            message = "Recording could not start. Check free storage."
        }
    }

    private fun drain() {
        try {
            while (true) {
                val n = NativeAudio.drain(chunk)
                if (n <= 0) break
                val b = ByteBuffer.allocate(n * 2).order(ByteOrder.LITTLE_ENDIAN)
                for (i in 0 until n) b.putShort(chunk[i])
                out?.write(b.array())
                bytes += n * 2
            }
        } catch (e: Exception) {
            stop("Recording stopped: storage error.")
        }
    }

    fun stop(why: String = "Saved in Music/VipinLiveVoice") {
        if (!active) return
        active = false
        handler.removeCallbacks(tick)
        NativeAudio.record(false)
        drain()
        try {
            out?.channel?.position(0)
            out?.write(header())
            out?.close()
            file?.close()
            val u = uri
            if (u != null) context.contentResolver.update(u,
                ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING, 0) }, null, null)
            message = why
        } catch (e: Exception) {
            message = "Could not finish the recording file."
        }
    }

    private fun header(): ByteArray = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN)
        .put("RIFF".toByteArray()).putInt(36 + bytes).put("WAVEfmt ".toByteArray())
        .putInt(16).putShort(1).putShort(1).putInt(rate).putInt(rate * 2).putShort(2).putShort(16)
        .put("data".toByteArray()).putInt(bytes).array()
}
