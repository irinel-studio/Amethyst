package com.irinelstudio.amethyst

import android.content.Context
import android.opengl.GLSurfaceView
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

class AmethystRenderer(
    private val getSettings: () -> AppSettings,
    private val getRunning: () -> Boolean,
    private val getFastForward: () -> Boolean,
    private val onFpsUpdate: (Int) -> Unit,
    private val onAutoSaveSram: () -> Unit
) : GLSurfaceView.Renderer {

    private var accMs = 0.0
    private var lastNs = 0L
    private var smoothDtMs = 16.7427
    private var frameCount = 0
    private var fpsCount = 0
    private var fpsLastNs = 0L
    private var fsCounter = 0
    private var autoSkip = false

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        NativeCore.glInit()
        lastNs = System.nanoTime()
        fpsLastNs = lastNs
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        NativeCore.glResize(width, height)
    }

    override fun onDrawFrame(gl: GL10?) {
        val s = getSettings()
        val running = getRunning()
        val ff = getFastForward()
        val now = System.nanoTime()
        val rawDtMs = if (lastNs == 0L) 16.7427 else ((now - lastNs) / 1_000_000.0).coerceIn(0.0, 50.0)
        lastNs = now
        val dtMs = if (!ff && rawDtMs in 13.0..20.5) {
            smoothDtMs = smoothDtMs * 0.85 + rawDtMs * 0.15
            smoothDtMs
        } else {
            rawDtMs
        }

        if (running) {
            val mul = if (ff) (listOf(2, 3, 4).getOrElse(s.spd) { 4 }) else 1
            accMs += dtMs * mul
            val ft = 1000.0 / 59.7275
            if (!ff && accMs > ft - 2.2 && accMs < ft + 2.2) accMs = ft
            val maxN = if (ff) mul else if (s.fs == 1) 2 else 1
            val fskip = if (s.fs == 2) 1 else if (s.fs == 3) 2 else 0
            val t0 = System.nanoTime()
            var n = 0
            while (accMs >= ft && n < maxN) {
                val willSkip = if (ff) {
                    accMs >= ft * 2 && n < maxN - 1
                } else {
                    (fskip > 0 && (fsCounter++ % (fskip + 1)) != 0) || (s.fs == 1 && (n > 0 || autoSkip))
                }
                autoSkip = false
                NativeCore.runFrame(willSkip, s.mute, s.vol, mul, s.aq == 0)
                accMs -= ft
                n++
                if (!willSkip) fpsCount++
            }
            if (!ff && s.fs == 1 && (System.nanoTime() - t0) > 13_000_000L) {
                autoSkip = true
            }
            if (accMs > ft * 2) accMs = ft
            if (s.asv == 1 && (++frameCount % 900 == 0)) {
                onAutoSaveSram()
            }
        } else {
            accMs = 0.0
        }

        NativeCore.glRender(s.lin == 1, s.fx)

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
    onFpsUpdate: (Int) -> Unit,
    onAutoSaveSram: () -> Unit,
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
                        onFpsUpdate = onFpsUpdate,
                        onAutoSaveSram = onAutoSaveSram
                    )
                )
                renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
                onViewReady(this)
            }
        }
    )
}
