package dev.bunnyloader

import android.app.Activity
import android.content.ComponentCallbacks2
import android.content.Intent
import android.content.res.Configuration
import android.os.Bundle
import android.os.Process
import android.util.Log
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceView
import android.view.Window
import android.widget.Toast
import bunny.MenuLocalization
import dev.bunnyloader.game.BootLog
import dev.bunnyloader.game.BundledRuntime
import dev.bunnyloader.game.DiscordPresence
import dev.bunnyloader.game.DotnetRuntime
import dev.bunnyloader.game.Eligibility
import dev.bunnyloader.game.GameTexts
import dev.bunnyloader.game.ModAudio
import dev.bunnyloader.game.ServerSync
import dev.bunnyloader.game.UnityHost
import dev.bunnyloader.mods.ModRepository
import dev.bunnyloader.nativebridge.NativeBridge
import dev.bunnyloader.nativebridge.NativeConfig
import dev.bunnyloader.util.Prefs
import dev.bunnyloader.util.TAG
import dev.bunnyloader.util.describe
import dev.bunnyloader.util.logFailure
import java.io.File
import java.lang.ref.WeakReference

class GameActivity : Activity() {

    companion object {
        private val frameLock = Any()
        private var pendingFrame: android.view.Choreographer.FrameCallback? = null
        private var frameHandler: android.os.Handler? = null
        private val renderPulse = Runnable {
            val frame = synchronized(frameLock) {
                pendingFrame.also { pendingFrame = null }
            }
            frame?.doFrame(System.nanoTime())
        }

        @JvmStatic
        @androidx.annotation.Keep
        fun scheduleWorldFrame(frame: android.view.Choreographer.FrameCallback, cancel: Boolean): Boolean {
            synchronized(frameLock) {
                if (cancel) {
                    if (pendingFrame === frame) {
                        frameHandler?.removeCallbacks(renderPulse)
                        pendingFrame = null
                        frameHandler = null
                    }
                    return false
                }
                val loop = android.os.Looper.myLooper() ?: return false
                if (pendingFrame != null) return pendingFrame === frame
                val handler = frameHandler?.takeIf { it.looper === loop }
                    ?: android.os.Handler(loop).also { frameHandler = it }
                if (!handler.postDelayed(renderPulse, 7L)) return false
                pendingFrame = frame
                return true
            }
        }

        private var currentRef: WeakReference<GameActivity>? = null

        val current: GameActivity? get() = currentRef?.get()

        private const val LOGS_KEPT = 3

        private const val ENABLE_NATIVE_CORE = true
    }

    private var sodiumHost: Arm32Sodium? = null
    private var host: UnityHost? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        requestWindowFeature(Window.FEATURE_NO_TITLE)
        super.onCreate(savedInstanceState)
        currentRef = WeakReference(this)
        BootLog.reset(this)
        BootLog.installCrashHandler(this)
        BootLog.captureLogcat(this)
        BootLog.add(this, "=== GameActivity.onCreate ===")

        val eligibility = Eligibility.check(this)
        BootLog.add(this, "eligibility: $eligibility")
        if (eligibility != Eligibility.Status.OK) {
            MenuLocalization.initialize(this)
            Toast.makeText(this, MenuLocalization.text(eligibility.messageKey), Toast.LENGTH_LONG).show()
            finish()
            return
        }

        if (!BundledRuntime.isPresent(this)) {
            fail(
                "This build does not contain the game runtime (libil2cpp.so missing " +
                    "from nativeLibraryDir).",
                null,
            )
            return
        }
        BootLog.add(this, "bundled runtime: " + BundledRuntime.describe(this))
        BundledRuntime.pairipCheck(this)?.let { fail(it, null); return }

        BundledRuntime.unityJavaCheck(this)?.let { fail(it, null); return }
        BundledRuntime.unityDataCheck(this)?.let { fail(it, null); return }
        BundledRuntime.load()?.let {
            fail("Could not load the game runtime: $it", null)
            return
        }
        BootLog.add(this, "runtime loaded")

        val sodiumPrefs = getSharedPreferences("settings", 0)
        val repo = ModRepository(this)
        val active = Arm32Sodium.supported && repo.hasEntry(Arm32Sodium.UID) && repo.isEnabled(Arm32Sodium.UID)
        intent.putExtra(Arm32Sodium.ENABLED, active)
        intent.putExtra(Arm32Sodium.SCALE, sodiumPrefs.getInt(Arm32Sodium.SCALE, 75))
        intent.putExtra(Arm32Sodium.QUALITY, sodiumPrefs.getInt(Arm32Sodium.QUALITY, 0))
        for (key in listOf(Arm32Sodium.UNCAP, Arm32Sodium.MALI, Arm32Sodium.GORE, Arm32Sodium.DUST)) {
            intent.putExtra(key, active && sodiumPrefs.getBoolean(key, false))
        }
        val sodium = Arm32Sodium(this).also { sodiumHost = it }
        if (ENABLE_NATIVE_CORE) startNativeCore() else
            BootLog.add(this, "native core DISABLED")

        val unity = UnityHost(this, classLoader)
        unity.onQuit = { finish() }

        val view = try {
            unity.create(this)
        } catch (t: Throwable) {
            fail("Failed to create the UnityPlayer", t)
            return
        }

        mUnityPlayer = unity.playerInstance()
        BootLog.add(this, "UnityPlayer created")
        host = unity
        setContentView(sodium.wrap(this, view))
        getSurfaceView()?.let { sodium.attach(it) }
        view.requestFocus()
        BootLog.add(this, "=== UnityPlayer running ===")
    }

    private fun newLogFile(dir: File): File {
        dir.mkdirs()
        dir.listFiles { f -> f.isFile && f.name.startsWith("bunny_") && f.name.endsWith(".txt") }
            .orEmpty()
            .sortedByDescending { it.name }
            .drop(LOGS_KEPT - 1)
            .forEach { it.delete() }
        val stamp = java.text.SimpleDateFormat("yyyy-MM-dd_HH-mm-ss", java.util.Locale.US)
            .format(java.util.Date())
        return File(dir, "bunny_$stamp.txt")
    }

    private fun startNativeCore() {
        if (!NativeBridge.ensureLoaded()) {
            Log.i(TAG, "native core missing (bl.nativeBuild=false) - continuing without mods")
            return
        }
        val repo = ModRepository(this)
        val prefs = Prefs(this)
        val logFile = newLogFile(File(repo.modsDir.parentFile ?: filesDir, "logs"))
        val session = ServerSync.takeSession(this)
        if (session != null) Log.i(TAG, "mod sync: opening with the server's ${session.mods.size} packages")
        val enabledMods = session?.mods ?: repo.enabledSpecs()
        if (Arm32Sodium.supported) {
            val lib = File(applicationInfo.nativeLibraryDir, "libzt.so")
            if (lib.isFile) android.system.Os.setenv("BL_ARMV7_LIBZT", lib.path, true)
        }
        val ok = runCatching {
            NativeBridge.init(
                NativeConfig(
                    gameLibDir = BundledRuntime.libDir(this).absolutePath,
                    modsDir = repo.modsDir.absolutePath,
                    enabledMods = enabledMods.toTypedArray(),
                    logPath = logFile.absolutePath,
                    cmdPath = if (prefs.devChannel) {
                        File(getExternalFilesDir(null), "bunny/cmd")
                            .also { it.parentFile?.mkdirs() }.absolutePath
                    } else "",
                    showErrors = prefs.errorPanel,
                    modMenu = prefs.devModMenu,
                    verboseLog = prefs.verboseLog,
                    gameVersion = BundledRuntime.VERSION_CODE,
                    fastBoot = prefs.quickStart,
                    quickPlayer = if (prefs.quickWorldFile.isNotEmpty()) prefs.quickPlayer else "",
                    quickWorld = prefs.quickWorldFile,
                    joinAddress = session?.address.orEmpty(),
                    joinPort = session?.port ?: 0,
                    joinPassword = session?.password.orEmpty(),
                    joinPlayer = session?.player.orEmpty(),
                    dotnetDir = runCatching { DotnetRuntime.prepare(this) }
                        .onFailure { logFailure("DotnetRuntime.prepare", it) }.getOrDefault(""),
                    gameTexts = runCatching { GameTexts.pack(this) }
                        .onFailure { logFailure("GameTexts.pack", it) }.getOrDefault(""),
                ),
            )
        }.onFailure { logFailure("NativeBridge.init", it) }.getOrDefault(false)

        if (ok) bindSodium()
        if (!ok) {
            Toast.makeText(this, "Nucleo nao iniciado - rodando sem mods", Toast.LENGTH_SHORT).show()
        }
        runCatching {
            DiscordPresence.start(this, enabledMods.filterNot { it.substringAfter('=').startsWith('@') }.map { it.substringBefore('=') })
        }.onFailure { logFailure("DiscordPresence.start", it) }
    }

    @JvmField var MouseInside: Boolean = false
    @JvmField var MouseMode: Int = 0
    @JvmField val PressedStates = BooleanArray(330)
    @JvmField var mUnityPlayer: Any? = null

    fun IsKeyPressed(code: Int): Boolean =
        code >= 0 && code < PressedStates.size && PressedStates[code]

    fun GetUnityKeyCode(androidKeyCode: Int): Int = when (androidKeyCode) {
        in KeyEvent.KEYCODE_A..KeyEvent.KEYCODE_Z -> androidKeyCode - KeyEvent.KEYCODE_A + 'a'.code
        in KeyEvent.KEYCODE_1..KeyEvent.KEYCODE_9 -> androidKeyCode - KeyEvent.KEYCODE_1 + '1'.code
        in KeyEvent.KEYCODE_F1..KeyEvent.KEYCODE_F12 -> androidKeyCode - KeyEvent.KEYCODE_F1 + 282
        KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> 27
        KeyEvent.KEYCODE_GRAVE -> '`'.code
        KeyEvent.KEYCODE_0 -> '0'.code
        KeyEvent.KEYCODE_SPACE -> ' '.code
        KeyEvent.KEYCODE_MINUS -> '-'.code
        KeyEvent.KEYCODE_EQUALS -> '='.code
        KeyEvent.KEYCODE_DEL -> 8
        KeyEvent.KEYCODE_FORWARD_DEL -> 127
        KeyEvent.KEYCODE_SHIFT_LEFT -> 304
        KeyEvent.KEYCODE_SHIFT_RIGHT -> 303
        KeyEvent.KEYCODE_ENTER -> 13
        KeyEvent.KEYCODE_DPAD_UP -> 273
        KeyEvent.KEYCODE_DPAD_DOWN -> 274
        KeyEvent.KEYCODE_DPAD_RIGHT -> 275
        KeyEvent.KEYCODE_DPAD_LEFT -> 276
        KeyEvent.KEYCODE_COMMA -> ','.code
        KeyEvent.KEYCODE_PERIOD -> '.'.code
        KeyEvent.KEYCODE_SLASH -> '/'.code
        KeyEvent.KEYCODE_ALT_LEFT -> 308
        KeyEvent.KEYCODE_ALT_RIGHT -> 307
        KeyEvent.KEYCODE_CTRL_RIGHT -> 305
        KeyEvent.KEYCODE_CTRL_LEFT -> 306
        KeyEvent.KEYCODE_CAPS_LOCK -> 301
        KeyEvent.KEYCODE_TAB -> 9
        KeyEvent.KEYCODE_LEFT_BRACKET -> '['.code
        KeyEvent.KEYCODE_RIGHT_BRACKET -> ']'.code
        KeyEvent.KEYCODE_APOSTROPHE -> '\''.code
        KeyEvent.KEYCODE_SEMICOLON -> ';'.code
        KeyEvent.KEYCODE_BACKSLASH -> '\\'.code
        else -> 0
    }

    fun SetMouseCursorMode(mode: Int) { MouseMode = mode }

    private external fun bindSodium()

    @androidx.annotation.Keep
    fun previewSodiumScale(percent: Int): Int {
        val metrics = resources.displayMetrics
        val (w, h) = Arm32Sodium.resolution(metrics.widthPixels, metrics.heightPixels,
            intent.getIntExtra(Arm32Sodium.QUALITY, 0), percent)
        return (w shl 16) or h
    }

    @androidx.annotation.Keep
    fun applySodiumScale(scale: Int) {
        val prefs = getSharedPreferences("sodium", 0)
        if (prefs.getInt(Arm32Sodium.SCALE, 0) != scale)
            prefs.edit().putInt(Arm32Sodium.SCALE, scale).apply()
    }

    fun SetSurfaceFrameRate(fps: Float) {
        getSurfaceView()?.let { sodiumHost?.frameRate(it, fps) }
    }

    fun getSurfaceView(): SurfaceView? = host?.surfaceView()

    private fun setPressed(code: Int, down: Boolean) {
        val u = GetUnityKeyCode(code)
        if (u > 0 && u < PressedStates.size) PressedStates[u] = down
    }

    override fun onStart() { super.onStart(); host?.start(); DiscordPresence.show() }
    override fun onResume() { super.onResume(); host?.resume(); ModAudio.resumeAll() }
    override fun onPause() { super.onPause(); host?.pause(); ModAudio.pauseAll() }
    override fun onStop() { super.onStop(); host?.stop(); DiscordPresence.hide() }

    override fun onDestroy() {
        if (currentRef?.get() === this) currentRef = null
        val hadHost = host != null
        DiscordPresence.stop {
            host?.destroy()
            if (hadHost) Process.killProcess(Process.myPid())
        }
        super.onDestroy()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        host?.newIntent(intent)
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        host?.configurationChanged(newConfig)
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        host?.windowFocusChanged(hasFocus)
    }

    override fun onLowMemory() { super.onLowMemory(); host?.lowMemory() }

    override fun onTrimMemory(level: Int) {
        super.onTrimMemory(level)
        if (level >= ComponentCallbacks2.TRIM_MEMORY_RUNNING_CRITICAL) host?.lowMemory()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_MULTIPLE && host?.injectEvent(event) == true) return true
        return super.dispatchKeyEvent(event)
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        setPressed(keyCode, true)
        return host?.injectEvent(event) ?: super.onKeyDown(keyCode, event)
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean {
        setPressed(keyCode, false)
        return host?.injectEvent(event) ?: super.onKeyUp(keyCode, event)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean =
        host?.injectEvent(event) ?: super.onTouchEvent(event)

    override fun onGenericMotionEvent(event: MotionEvent): Boolean =
        host?.injectEvent(event) ?: super.onGenericMotionEvent(event)

    private fun fail(what: String, t: Throwable?) {
        BootLog.fail(this, what, t)
        if (t != null) logFailure(what, t) else Log.e(TAG, "FAILED: $what")
        val detail = t?.describe() ?: "no details"
        Toast.makeText(this, "$what: $detail", Toast.LENGTH_LONG).show()
        finish()
    }
}
