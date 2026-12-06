package com.irinelstudio.amethyst

import android.content.ContentValues
import android.content.Context
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.media.MediaMuxer
import android.os.Build
import android.os.Environment
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Gravador de vídeo interno: grava a imagem e o som do jogo direto do emulador
 * (sem gravar a tela do celular), então os controles na tela não aparecem no vídeo.
 * Opcionalmente desenha o controle (botões que acendem ao apertar) nas laterais pretas do vídeo (overlay != 0).
 *
 * O tempo do vídeo só anda enquanto o jogo está rodando: abrir o menu pausa a gravação.
 * O arquivo final vai para Movies/Amethyst (Android 10+) ou para a pasta do app.
 */
class GameRecorder(
    private val context: Context,
    private val isGba: Boolean,
    private val overlay: Int,
    private val gameName: String,
    private val onFinished: (ok: Boolean, message: String) -> Unit
) {
    @Volatile private var stopRequested = false
    private var gen = 0
    @Volatile var elapsedMs: Long = 0L
        private set

    private var thread: Thread? = null
    private val main = Handler(Looper.getMainLooper())

    private lateinit var video: MediaCodec
    private lateinit var audio: MediaCodec
    private var width = 0
    private var height = 0
    private var sampleRate = 48000
    private val tmpFile = File(context.cacheDir, "amethyst-rec.mp4")

    /** Prepara os codificadores e começa. Devolve uma mensagem de erro, ou null se começou. */
    fun start(): String? {
        gen = ++lastGen
        sampleRate = NativeCore.recordStart().takeIf { it in 8000..192000 } ?: 48000
        val v = createVideoEncoder() ?: run {
            NativeCore.recordStop()
            return "Este aparelho não tem codificador de vídeo compatível"
        }
        video = v
        try {
            val af = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_AAC, sampleRate, 2).apply {
                setInteger(MediaFormat.KEY_AAC_PROFILE, MediaCodecInfo.CodecProfileLevel.AACObjectLC)
                setInteger(MediaFormat.KEY_BIT_RATE, 160_000)
                setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, 16384)
            }
            audio = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_AAC)
            audio.configure(af, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            video.start()
            audio.start()
        } catch (e: Exception) {
            try { video.release() } catch (_: Exception) {}
            NativeCore.recordStop()
            return "Não foi possível iniciar a gravação"
        }
        thread = Thread({ runLoop() }, "AmethystRecorder").apply {
            priority = Thread.NORM_PRIORITY + 1
            start()
        }
        return null
    }

    /** Pede para parar; o arquivo é finalizado e salvo em segundo plano. */
    fun stop() {
        stopRequested = true
    }

    private fun createVideoEncoder(): MediaCodec? {
        // Tela larga (16:9) com o jogo no centro e o controle nas laterais pretas.
        // Altura múltipla de 16 para o codificador aceitar em qualquer aparelho.
        val sizes = listOf(1280 to 720, 960 to 544, 640 to 368)
        for ((w, h) in sizes) {
            var codec: MediaCodec? = null
            try {
                codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC)
                val fmt = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, w, h).apply {
                    setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible)
                    setInteger(MediaFormat.KEY_BIT_RATE, if (w * h > 400_000) 8_000_000 else 5_000_000)
                    setInteger(MediaFormat.KEY_FRAME_RATE, FPS)
                    setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
                }
                codec.configure(fmt, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
                width = w
                height = h
                return codec
            } catch (_: Exception) {
                try { codec?.release() } catch (_: Exception) {}
            }
        }
        return null
    }

    // ---------- Laço de gravação (thread própria) ----------

    private var muxer: MediaMuxer? = null
    private var videoTrack = -1
    private var audioTrack = -1
    private var muxerStarted = false
    private val lastPts = LongArray(2) { -1L }
    private val pending = ArrayList<Triple<Int, ByteArray, MediaCodec.BufferInfo>>()
    private var videoFrames = 0
    private var audioFramesQueued = 0L
    private val pcm = ShortArray(8192 * 2)

    private fun runLoop() {
        var ok = false
        var message = "Erro ao salvar o vídeo"
        try {
            tmpFile.delete()
            muxer = MediaMuxer(tmpFile.absolutePath, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4)
            val frameNs = 1_000_000_000L / FPS
            var mediaNs = 0L
            var nextFrameNs = 0L
            var lastWall = System.nanoTime()
            val info = MediaCodec.BufferInfo()

            while (!stopRequested) {
                val now = System.nanoTime()
                if (NativeCore.isEmuRunning()) mediaNs += now - lastWall
                lastWall = now
                elapsedMs = mediaNs / 1_000_000L

                if (mediaNs >= nextFrameNs) {
                    queueVideoFrame(nextFrameNs / 1000L)
                    nextFrameNs += frameNs
                    // Celular atrasou muito: pula quadros em vez de acumular.
                    if (mediaNs - nextFrameNs > frameNs * 4) nextFrameNs = mediaNs
                }
                feedAudio(mediaNs)
                drain(video, VIDEO, info, false)
                drain(audio, AUDIO, info, false)
                Thread.sleep(3)
            }

            // Fim: avisa os codificadores e esvazia o que sobrou.
            signalEos(video, (nextFrameNs / 1000L))
            signalEos(audio, audioFramesQueued * 1_000_000L / sampleRate)
            val deadline = System.nanoTime() + 3_000_000_000L
            var vDone = false
            var aDone = false
            while ((!vDone || !aDone) && System.nanoTime() < deadline) {
                if (!vDone) vDone = drain(video, VIDEO, info, true)
                if (!aDone) aDone = drain(audio, AUDIO, info, true)
            }
            if (muxerStarted && videoFrames > 0) {
                muxer?.stop()
                ok = true
            } else {
                message = "Gravação muito curta, nada foi salvo"
            }
        } catch (e: Exception) {
            ok = false
        } finally {
            // Só desliga a captura nativa se nenhuma gravação nova começou nesse meio-tempo.
            if (lastGen == gen) NativeCore.recordStop()
            try { video.stop() } catch (_: Exception) {}
            try { video.release() } catch (_: Exception) {}
            try { audio.stop() } catch (_: Exception) {}
            try { audio.release() } catch (_: Exception) {}
            try { muxer?.release() } catch (_: Exception) {}
        }
        if (ok) {
            val where = publish()
            if (where != null) message = "Vídeo salvo em $where" else ok = false
        }
        tmpFile.delete()
        val finalOk = ok
        val finalMsg = message
        main.post { onFinished(finalOk, finalMsg) }
    }

    private fun queueVideoFrame(ptsUs: Long) {
        val idx = video.dequeueInputBuffer(2_000)
        if (idx < 0) return
        val img = video.getInputImage(idx)
        var filled = false
        if (img != null) {
            val p = img.planes
            if (p.size >= 3) {
                filled = NativeCore.recordFillYuv(
                    p[0].buffer, p[0].rowStride,
                    p[1].buffer, p[2].buffer, p[1].rowStride, p[1].pixelStride,
                    width, height, overlay
                )
            }
        }
        if (filled) {
            video.queueInputBuffer(idx, 0, width * height * 3 / 2, ptsUs, 0)
            videoFrames++
        } else {
            video.queueInputBuffer(idx, 0, 0, ptsUs, 0)
        }
    }

    private fun feedAudio(mediaNs: Long) {
        val target = mediaNs * sampleRate / 1_000_000_000L
        val maxLead = sampleRate / 4L
        // Pega o som que o jogo produziu, sem passar muito à frente da imagem.
        while (true) {
            val room = (target + maxLead - audioFramesQueued).coerceIn(0L, 4096L).toInt()
            if (room <= 0) {
                NativeCore.recordReadAudio(pcm, 8192) // descarta o excesso
                break
            }
            val got = NativeCore.recordReadAudio(pcm, room)
            if (got <= 0) break
            if (!queuePcm(pcm, got)) return
        }
        // Jogo mudo ou em câmera lenta: completa com silêncio para não perder o sincronismo.
        val lag = target - audioFramesQueued
        if (lag > maxLead) {
            var fill = (lag - sampleRate / 10L).toInt()
            java.util.Arrays.fill(pcm, 0.toShort())
            while (fill > 0) {
                val n = minOf(fill, 4096)
                if (!queuePcm(pcm, n)) return
                fill -= n
            }
        }
    }

    private fun queuePcm(src: ShortArray, frames: Int): Boolean {
        var off = 0
        while (off < frames) {
            val idx = audio.dequeueInputBuffer(2_000)
            if (idx < 0) return false
            val buf = audio.getInputBuffer(idx) ?: return false
            buf.clear()
            buf.order(ByteOrder.nativeOrder())
            val n = minOf(frames - off, buf.capacity() / 4)
            buf.asShortBuffer().put(src, off * 2, n * 2)
            val pts = audioFramesQueued * 1_000_000L / sampleRate
            audio.queueInputBuffer(idx, 0, n * 4, pts, 0)
            audioFramesQueued += n
            off += n
        }
        return true
    }

    private fun signalEos(codec: MediaCodec, ptsUs: Long) {
        for (i in 0 until 50) {
            val idx = codec.dequeueInputBuffer(10_000)
            if (idx >= 0) {
                codec.queueInputBuffer(idx, 0, 0, ptsUs, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                return
            }
            drain(codec, if (codec === video) VIDEO else AUDIO, MediaCodec.BufferInfo(), false)
        }
    }

    /** Copia a saída do codificador para o MP4. Devolve true quando chegou o fim do fluxo. */
    private fun drain(codec: MediaCodec, kind: Int, info: MediaCodec.BufferInfo, ending: Boolean): Boolean {
        while (true) {
            val idx = codec.dequeueOutputBuffer(info, if (ending) 10_000 else 0)
            when {
                idx == MediaCodec.INFO_TRY_AGAIN_LATER -> return false
                idx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                    val m = muxer ?: return false
                    if (kind == VIDEO && videoTrack < 0) videoTrack = m.addTrack(codec.outputFormat)
                    if (kind == AUDIO && audioTrack < 0) audioTrack = m.addTrack(codec.outputFormat)
                    if (!muxerStarted && videoTrack >= 0 && audioTrack >= 0) {
                        m.start()
                        muxerStarted = true
                        for ((k, data, bi) in pending) writeSample(k, ByteBuffer.wrap(data), bi)
                        pending.clear()
                    }
                }
                idx >= 0 -> {
                    val buf = codec.getOutputBuffer(idx)
                    val eos = (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0
                    val isConfig = (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0
                    if (buf != null && info.size > 0 && !isConfig) {
                        buf.position(info.offset)
                        buf.limit(info.offset + info.size)
                        if (muxerStarted) {
                            writeSample(kind, buf, info)
                        } else if (pending.size < 600) {
                            val copy = ByteArray(info.size)
                            buf.get(copy)
                            val bi = MediaCodec.BufferInfo().apply { set(0, info.size, info.presentationTimeUs, info.flags) }
                            pending.add(Triple(kind, copy, bi))
                        }
                    }
                    codec.releaseOutputBuffer(idx, false)
                    if (eos) return true
                }
            }
        }
    }

    private fun writeSample(kind: Int, buf: ByteBuffer, info: MediaCodec.BufferInfo) {
        val track = if (kind == VIDEO) videoTrack else audioTrack
        if (info.presentationTimeUs <= lastPts[kind]) info.presentationTimeUs = lastPts[kind] + 1
        lastPts[kind] = info.presentationTimeUs
        muxer?.writeSampleData(track, buf, info)
    }

    /** Move o MP4 pronto para a galeria. Devolve onde ficou, ou null se falhou. */
    private fun publish(): String? {
        val safe = gameName.replace(Regex("[^A-Za-z0-9 _-]"), "").trim().take(40).ifEmpty { "Jogo" }
        val fileName = "Amethyst-$safe-${System.currentTimeMillis()}.mp4"
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val cv = ContentValues().apply {
                    put(MediaStore.Video.Media.DISPLAY_NAME, fileName)
                    put(MediaStore.Video.Media.MIME_TYPE, "video/mp4")
                    put(MediaStore.Video.Media.RELATIVE_PATH, Environment.DIRECTORY_MOVIES + "/Amethyst")
                    put(MediaStore.Video.Media.IS_PENDING, 1)
                }
                val resolver = context.contentResolver
                val uri = resolver.insert(MediaStore.Video.Media.EXTERNAL_CONTENT_URI, cv) ?: return null
                resolver.openOutputStream(uri)?.use { out -> tmpFile.inputStream().use { it.copyTo(out) } }
                    ?: run { resolver.delete(uri, null, null); return null }
                cv.clear()
                cv.put(MediaStore.Video.Media.IS_PENDING, 0)
                resolver.update(uri, cv, null, null)
                "Movies/Amethyst"
            } else {
                val dir = context.getExternalFilesDir(Environment.DIRECTORY_MOVIES) ?: context.filesDir
                tmpFile.copyTo(File(dir, fileName), overwrite = true)
                "a pasta do app (Android/data)"
            }
        } catch (_: Exception) {
            null
        }
    }

    companion object {
        private const val FPS = 60
        private const val VIDEO = 0
        private const val AUDIO = 1
        @Volatile private var lastGen = 0
    }
}
