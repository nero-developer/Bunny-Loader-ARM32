package dev.bunnyloader

import android.app.Activity
import android.opengl.EGL14 as EGL
import android.opengl.GLES20
import android.os.Process
import android.system.Os
import android.view.SurfaceView

class Arm32Sodium(activity: Activity) {
    private val enabled = supported && activity.intent.getBooleanExtra(ENABLED, false)
    private val launcherScale = activity.intent.getIntExtra(SCALE, 75).coerceIn(25, 100)
    val overrideScale = if (enabled) runCatching {
        val root = checkNotNull(activity.getExternalFilesDir(null)?.parentFile)
        val file = java.io.File(root, "ModConfigs/BunnyLoader_ARM32Sodium.json")
        if (!file.isFile || file.length() > 65536) return@runCatching 0
        val settings = org.json.JSONObject(file.readText())
        val scale = settings.optInt("ResolutionScale", 80).coerceIn(25, 100)
        if (settings.optBoolean("OverrideResolution")) scale else 0
    }.getOrDefault(0) else 0
    private val requested = overrideScale.takeIf { it > 0 } ?: launcherScale
    private val quality = activity.intent.getIntExtra(QUALITY, 0).coerceIn(0, 2160)
    private val uncap = enabled && activity.intent.getBooleanExtra(UNCAP, false)
    private val mali = activity.intent.getBooleanExtra(MALI, false)

    init {
        if (supported) {
            fun flag(key: String, value: Boolean) {
                if (enabled && value) Os.setenv(key, "1", true) else Os.unsetenv(key)
            }
            if (enabled) android.util.Log.i("BunnyLoader", "Sodium: Mediatek Optimizer=$mali, Uncap FPS=" + activity.intent.getBooleanExtra(UNCAP, false))
            flag("BL_ARM32_SODIUM", true)
            flag("BL_ARM32_MALI", mali)
            flag("BL_SIMPLE_SCENERY", uncap && mali && quality in 1..480)
            flag("BL_ARM32_UNCAP_FPS", activity.intent.getBooleanExtra(UNCAP, false))
            if (uncap) {
                val display = activity.windowManager.defaultDisplay
                val mode = display.mode
                val hz = display.supportedModes.filter {
                    it.physicalWidth == mode.physicalWidth && it.physicalHeight == mode.physicalHeight
                }.maxOfOrNull { it.refreshRate } ?: mode.refreshRate
                Os.setenv("BL_PRESENT_HZ", hz.toInt().coerceIn(30, 240).toString(), true)
            }
            val visuals = activity.getSharedPreferences("sodiumVisuals", 0)
            for (key in listOf(GORE, DUST)) {
                val hidden = visuals.getBoolean(key, activity.intent.getBooleanExtra(key, false))
                activity.intent.putExtra(key, hidden)
                flag(if (key == GORE) "BL_ARM32_HIDE_GORE" else "BL_ARM32_HIDE_DUST", hidden)
            }
        }
    }

    private val touchTransform = android.graphics.Matrix()

    fun wrap(activity: Activity, game: android.view.View): android.view.View {
        if (!enabled) return game
        return object : android.widget.FrameLayout(activity) {
            override fun dispatchTouchEvent(event: android.view.MotionEvent): Boolean {
                if (touchTransform.isIdentity) return super.dispatchTouchEvent(event)
                val scaled = android.view.MotionEvent.obtain(event)
                return try {
                    scaled.transform(touchTransform)
                    super.dispatchTouchEvent(scaled)
                } finally {
                    scaled.recycle()
                }
            }
        }.apply { addView(game, android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT) }
    }

    fun frameRate(view: SurfaceView, requested: Float) {
        if (android.os.Build.VERSION.SDK_INT < 30) return
        val surface = view.holder.surface
        if (!surface.isValid) return
        val rate = if (uncap) {
            val display = view.display ?: return
            val mode = display.mode
            display.supportedModes.filter {
                it.physicalWidth == mode.physicalWidth && it.physicalHeight == mode.physicalHeight
            }.maxOfOrNull { it.refreshRate } ?: mode.refreshRate
        } else requested
        runCatching { surface.setFrameRate(rate, android.view.Surface.FRAME_RATE_COMPATIBILITY_DEFAULT) }
            .onFailure { android.util.Log.w("BunnyLoader", "Surface frame rate $rate", it) }
    }

    fun attach(surface: SurfaceView) {
        if (!enabled) return
        var width = 0
        var height = 0
        var retries = 0
        fun resize() {
            val percent = requested
            val w = surface.width
            val h = surface.height
            if (w < 2 || h < 2) return
            val (x, y) = resolution(w, h, quality, percent)
            val frame = surface.holder.surfaceFrame
            if (frame.width() > 0 && frame.height() > 0)
                touchTransform.setScale(frame.width().toFloat() / w, frame.height().toFloat() / h)
            if (x == width && y == height) return
            retries = 0
            width = x
            height = y
            surface.holder.setFixedSize(x, y)
            android.util.Log.i("BunnyLoader", "ARM32 Sodium $w x $h -> $x x $y ($percent%)")
        }
        surface.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> resize() }
        resize()
        surface.holder.addCallback(object : android.view.SurfaceHolder.Callback {
            override fun surfaceCreated(holder: android.view.SurfaceHolder) {
                if (uncap) frameRate(surface, 0f)
                surface.post { resize() }
            }
            override fun surfaceDestroyed(holder: android.view.SurfaceHolder) { width = 0; height = 0 }
            override fun surfaceChanged(holder: android.view.SurfaceHolder, format: Int, w: Int, h: Int) {
                android.util.Log.i("BunnyLoader", "ARM32 Sodium: buffer $w x $h, target $width x $height")
                if (surface.width > 0 && surface.height > 0 && w > 0 && h > 0)
                    touchTransform.setScale(w.toFloat() / surface.width, h.toFloat() / surface.height)
                if (w == width && h == height) {
                    retries = 0
                } else if (width > 0 && retries < 2) {
                    retries++
                    surface.post {
                        val frame = holder.surfaceFrame
                        if (surface.isAttachedToWindow && width > 0 &&
                            (frame.width() != width || frame.height() != height)) holder.setFixedSize(width, height)
                    }
                } else if (width > 0) {
                    android.util.Log.w("BunnyLoader", "Sodium: requested resolution not applied, using $w x $h")
                }
            }
        })
    }

    companion object {
        val supported = !Process.is64Bit() && android.os.Build.SUPPORTED_32_BIT_ABIS.contains("armeabi-v7a")
        const val UID = "2ff5d2dd-4af1-4cf4-b33c-d38f4eedd216"
        const val ENABLED = "sodium"
        const val SCALE = "sodiumScale"
        const val QUALITY = "sodiumQuality"
        const val MALI = "sodiumMali"
        const val DUST = "sodiumDust"
        const val GORE = "sodiumGore"

        val maliGpu by lazy {
            android.os.Build.HARDWARE.startsWith("mt", true) ||
                (android.os.Build.VERSION.SDK_INT >= 31 && android.os.Build.SOC_MANUFACTURER.equals("MediaTek", true)) ||
                runCatching { renderer().contains("Mali", true) }.getOrDefault(false)
        }

        private fun renderer(): String {
            val display = EGL.eglGetDisplay(EGL.EGL_DEFAULT_DISPLAY)
            if (display == EGL.EGL_NO_DISPLAY || !EGL.eglInitialize(display, null, 0, null, 0)) return ""
            var context = EGL.EGL_NO_CONTEXT
            var surface = EGL.EGL_NO_SURFACE
            try {
                val attrs = intArrayOf(EGL.EGL_RENDERABLE_TYPE, EGL.EGL_OPENGL_ES2_BIT,
                    EGL.EGL_SURFACE_TYPE, EGL.EGL_PBUFFER_BIT, EGL.EGL_NONE)
                val configs = arrayOfNulls<android.opengl.EGLConfig>(1)
                if (!EGL.eglChooseConfig(display, attrs, 0, configs, 0, 1, IntArray(1), 0)) return ""
                val config = configs[0] ?: return ""
                context = EGL.eglCreateContext(display, config, EGL.EGL_NO_CONTEXT,
                    intArrayOf(EGL.EGL_CONTEXT_CLIENT_VERSION, 2, EGL.EGL_NONE), 0)
                if (context == EGL.EGL_NO_CONTEXT) return ""
                surface = EGL.eglCreatePbufferSurface(display, config,
                    intArrayOf(EGL.EGL_WIDTH, 1, EGL.EGL_HEIGHT, 1, EGL.EGL_NONE), 0)
                if (surface == EGL.EGL_NO_SURFACE || !EGL.eglMakeCurrent(display, surface, surface, context)) return ""
                return GLES20.glGetString(GLES20.GL_RENDERER).orEmpty()
            } finally {
                if (context != EGL.EGL_NO_CONTEXT && EGL.eglGetCurrentContext() == context) {
                    EGL.eglMakeCurrent(display, EGL.EGL_NO_SURFACE, EGL.EGL_NO_SURFACE, EGL.EGL_NO_CONTEXT)
                }
                if (surface != EGL.EGL_NO_SURFACE) EGL.eglDestroySurface(display, surface)
                if (context != EGL.EGL_NO_CONTEXT) EGL.eglDestroyContext(display, context)
                EGL.eglTerminate(display)
            }
        }

        fun resolution(width: Int, height: Int, quality: Int, percent: Int): Pair<Int, Int> {
            val short = minOf(width, height).coerceAtLeast(1)
            val cap = if (quality > 0) minOf(quality, short) else short
            val ratio = cap.toDouble() * percent.coerceIn(25, 100) / (short * 100.0)
            fun even(value: Int) = maxOf(2, (value * ratio).toInt() and -2)
            return even(width) to even(height)
        }

        const val UNCAP = "sodiumBreak"
    }
}
