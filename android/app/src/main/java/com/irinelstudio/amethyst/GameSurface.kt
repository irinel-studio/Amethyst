package com.irinelstudio.amethyst

import android.content.Context
import android.opengl.GLSurfaceView
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.roundToInt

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
                if (s.asv == 1 && (frameCount / 120) != (prev / 120)) {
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

private fun applyMaliSurfaceScale(view: GLSurfaceView, viewW: Int, viewH: Int, resScale: Int, fx: Int) {
    if (viewW <= 0 || viewH <= 0) return
    var targetW = viewW
    var targetH = viewH
    val useFull = (resScale == 1) || (resScale == 0 && fx != 0)
    if (!useFull) {
        when (resScale) {
            2 -> {
                targetW = (viewW * 0.75f).roundToInt().coerceAtLeast(minOf(viewW, 480))
                targetH = (viewH * (targetW.toFloat() / viewW)).roundToInt().coerceAtLeast(1)
            }
            3 -> {
                targetW = (viewW * 0.50f).roundToInt().coerceAtLeast(minOf(viewW, 400))
                targetH = (viewH * (targetW.toFloat() / viewW)).roundToInt().coerceAtLeast(1)
            }
            else -> {
                if (viewW > 960) {
                    targetW = 960
                    targetH = (viewH * (960f / viewW)).roundToInt().coerceAtLeast(1)
                }
            }
        }
    }
    val key = "$viewW:$viewH:$targetW:$targetH:$useFull"
    if (view.tag == key) return
    view.tag = key
    if (useFull || (targetW == viewW && targetH == viewH)) {
        view.holder.setSizeFromLayout()
    } else {
        view.holder.setFixedSize(targetW, targetH)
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
    val curSettings = getSettings()
    val curRunning = getRunning()
    AndroidView(
        modifier = modifier,
        factory = { ctx: Context ->
            GLSurfaceView(ctx).apply {
                setEGLContextClientVersion(3)
                try {
                    // EGL 888-0-0-0 elimina Depth/Stencil/Alpha do tile buffer da GPU Mali TBDR
                    setEGLConfigChooser(8, 8, 8, 0, 0, 0)
                } catch (_: Exception) {}
                preserveEGLContextOnPause = true
                // Telas de 90/120 Hz: pede 60 Hz enquanto o jogo roda (o Game Boy é ~60 quadros/s).
                // Sem isso a GPU redesenha o mesmo quadro 2x, gastando bateria e esquentando celulares fracos.
                if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.R) {
                    holder.addCallback(object : android.view.SurfaceHolder.Callback {
                        override fun surfaceCreated(h: android.view.SurfaceHolder) {
                            try {
                                h.surface.setFrameRate(60f, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
                            } catch (_: Exception) {}
                        }
                        override fun surfaceChanged(h: android.view.SurfaceHolder, format: Int, w: Int, hgt: Int) {}
                        override fun surfaceDestroyed(h: android.view.SurfaceHolder) {}
                    })
                }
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
                addOnLayoutChangeListener { v, left, top, right, bottom, _, _, _, _ ->
                    val sNow = getSettings()
                    applyMaliSurfaceScale(v as GLSurfaceView, right - left, bottom - top, sNow.resScale, sNow.fx)
                }
                renderMode = if (getRunning()) GLSurfaceView.RENDERMODE_CONTINUOUSLY else GLSurfaceView.RENDERMODE_WHEN_DIRTY
                onViewReady(this)
            }
        },
        update = { view ->
            val targetMode = if (curRunning) GLSurfaceView.RENDERMODE_CONTINUOUSLY else GLSurfaceView.RENDERMODE_WHEN_DIRTY
            if (view.renderMode != targetMode) {
                view.renderMode = targetMode
            }
            applyMaliSurfaceScale(view, view.width, view.height, curSettings.resScale, curSettings.fx)
            if (!curRunning) {
                view.requestRender()
            }
        }
    )
}
