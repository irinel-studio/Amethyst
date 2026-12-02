package com.irinelstudio.amethyst

import android.content.Context
import android.opengl.GLSurfaceView
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

class RewindBuffer(private val capacity: Int = 24) {
    private val ring = ArrayDeque<ByteArray>(capacity)

    @Synchronized
    fun push(state: ByteArray) {
        if (ring.size >= capacity) ring.removeFirst()
        ring.addLast(state)
    }

    @Synchronized
    fun pop(): ByteArray? = if (ring.isNotEmpty()) ring.removeLast() else null

    @Synchronized
    fun clear() = ring.clear()

    @Synchronized
    fun size(): Int = ring.size
}

class AmethystRenderer(
    private val getSettings: () -> AppSettings,
    private val getRunning: () -> Boolean,
    private val getFastForward: () -> Boolean,
    private val getSlowMotion: () -> Boolean,
    private val rewindBuffer: RewindBuffer,
    private val onFpsUpdate: (Int) -> Unit,
    private val onAutoSaveSram: () -> Unit,
    private val onPipTick: () -> Unit
) : GLSurfaceView.Renderer {

    private var frameCount = 0
    private var fpsCount = 0
    private var fpsLastNs = 0L

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        NativeCore.glInit()
        fpsLastNs = System.nanoTime()
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        NativeCore.glResize(width, height)
    }

    override fun onDrawFrame(gl: GL10?) {
        val s = getSettings()
        val running = getRunning()
        val ff = getFastForward()
        val slow = getSlowMotion() && !ff
        val mul = if (ff) (listOf(2, 3, 4, 6, 8, 10).getOrElse(s.spd) { 4 }) else 1

        NativeCore.syncEmuState(
            running = running,
            mute = s.mute,
            vol = s.vol,
            ffMul = mul,
            slowMo = slow,
            lowAudioQ = (s.aq == 0),
            fsMode = s.fs,
            batSaver = s.batSaver
        )
        val fxFlags = s.fx or (if (s.lcdColor) 4 else 0)
        NativeCore.glRender(s.lin == 1, fxFlags, s.ghost, s.bright, s.contrast, s.sat)

        if (running) {
            val delta = NativeCore.consumeFrameDelta()
            if (delta > 0) {
                val prev = frameCount
                frameCount += delta
                fpsCount += delta
                if (s.rewindOn && !ff && (frameCount / 45) != (prev / 45)) {
                    NativeCore.saveState()?.let { rewindBuffer.push(it) }
                }
                if (s.asv == 1 && (frameCount / 900) != (prev / 900)) {
                    onAutoSaveSram()
                }
                if ((frameCount and 1) == 0) onPipTick()
            }
        }

        val now = System.nanoTime()
        if (s.sfps && running && (now - fpsLastNs) >= 500_000_000L) {
            val fps = ((fpsCount * 1_000_000_000.0) / (now - fpsLastNs)).toInt()
            fpsCount = 0
            fpsLastNs = now
            onFpsUpdate(fps)
        }
    }
}

@Composable
fun GameGlSurface(
    modifier: Modifier = Modifier,
    getSettings: () -> AppSettings,
    getRunning: () -> Boolean,
    getFastForward: () -> Boolean,
    getSlowMotion: () -> Boolean,
    rewindBuffer: RewindBuffer,
    onFpsUpdate: (Int) -> Unit,
    onAutoSaveSram: () -> Unit,
    onPipTick: () -> Unit = {},
    onViewReady: (GLSurfaceView) -> Unit
) {
    AndroidView(
        modifier = modifier,
        factory = { ctx: Context ->
            GLSurfaceView(ctx).apply {
                setEGLContextClientVersion(3)
                preserveEGLContextOnPause = true
                setRenderer(
                    AmethystRenderer(
                        getSettings = getSettings,
                        getRunning = getRunning,
                        getFastForward = getFastForward,
                        getSlowMotion = getSlowMotion,
                        rewindBuffer = rewindBuffer,
                        onFpsUpdate = onFpsUpdate,
                        onAutoSaveSram = onAutoSaveSram,
                        onPipTick = onPipTick
                    )
                )
                renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
                onViewReady(this)
            }
        }
    )
}
