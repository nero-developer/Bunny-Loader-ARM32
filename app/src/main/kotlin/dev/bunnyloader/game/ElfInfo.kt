package dev.bunnyloader.game

import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder

object ElfInfo {
    private const val PT_LOAD = 1
    private const val PT_DYNAMIC = 2
    private const val DT_NULL = 0L
    private const val DT_NEEDED = 1L
    private const val DT_STRTAB = 5L

    private class Load(val off: Long, val vaddr: Long, val filesz: Long)

    fun needed(f: File): List<String> = runCatching {
        RandomAccessFile(f, "r").use { raf ->
            fun read(at: Long, n: Int): ByteBuffer {
                require(at >= 0 && n in 0..(16 * 1024 * 1024) && at <= raf.length() - n)
                val b = ByteArray(n)
                raf.seek(at)
                raf.readFully(b)
                return ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN)
            }

            val eh = read(0, 52)
            if (eh.getInt(0) != 0x464c457f || eh.get(5).toInt() != 1) return emptyList()
            val wide = when (eh.get(4).toInt()) {
                1 -> false
                2 -> true
                else -> return emptyList()
            }
            val word = if (wide) 8 else 4
            fun ByteBuffer.address(at: Int) = if (wide) getLong(at) else getInt(at).toLong() and 0xffffffffL
            val header = if (wide) read(0, 64) else eh
            val phoff = header.address(if (wide) 32 else 28)
            val phentsize = header.getShort(if (wide) 54 else 42).toInt() and 0xffff
            val phnum = header.getShort(if (wide) 56 else 44).toInt() and 0xffff
            val minimum = if (wide) 56 else 32
            if (phoff <= 0 || phentsize < minimum || phnum == 0 || phentsize.toLong() * phnum > raf.length()) return emptyList()

            val ph = read(phoff, phentsize * phnum)
            val loads = ArrayList<Load>()
            var dynOff = 0L
            var dynSize = 0L
            for (i in 0 until phnum) {
                val o = i * phentsize
                when (ph.getInt(o)) {
                    PT_LOAD -> loads += Load(ph.address(o + word), ph.address(o + 2 * word), ph.address(o + 4 * word))
                    PT_DYNAMIC -> { dynOff = ph.address(o + word); dynSize = ph.address(o + 4 * word) }
                }
            }
            if (dynOff == 0L || dynSize !in 1L..16777216L) return emptyList()

            val dyn = read(dynOff, dynSize.toInt())
            var strtabVaddr = -1L
            val offsets = ArrayList<Long>()
            var o = 0
            while (o + 2 * word <= dynSize) {
                val tag = dyn.address(o)
                val value = dyn.address(o + word)
                if (tag == DT_NULL) break
                if (tag == DT_STRTAB) strtabVaddr = value
                if (tag == DT_NEEDED) offsets += value
                o += 2 * word
            }
            if (strtabVaddr < 0 || offsets.isEmpty()) return emptyList()

            val load = loads.firstOrNull { strtabVaddr >= it.vaddr && strtabVaddr < it.vaddr + it.filesz }
                ?: return emptyList()
            val strtabOff = load.off + (strtabVaddr - load.vaddr)

            offsets.mapNotNull { rel ->
                runCatching {
                    raf.seek(strtabOff + rel)
                    buildString {
                        while (length < 4096) {
                            val c = raf.read()
                            if (c <= 0) break
                            append(c.toChar())
                        }
                    }.ifBlank { null }
                }.getOrNull()
            }
        }
    }.getOrDefault(emptyList())
}
