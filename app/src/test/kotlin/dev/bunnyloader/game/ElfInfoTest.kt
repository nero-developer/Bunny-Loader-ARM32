package dev.bunnyloader.game

import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.junit.Assert.assertEquals
import org.junit.Test

class ElfInfoTest {
    @Test fun arm32() = checkImage(false)
    @Test fun arm64() = checkImage(true)

    private fun checkImage(wide: Boolean) {
        val file = File.createTempFile("runtime", ".so")
        try {
            val buf = ByteBuffer.allocate(512).order(ByteOrder.LITTLE_ENDIAN)
            val word = if (wide) 8 else 4
            fun address(at: Int, value: Int) {
                if (wide) buf.putLong(at, value.toLong()) else buf.putInt(at, value)
            }
            buf.putInt(0, 0x464c457f)
            buf.put(4, if (wide) 2 else 1)
            buf.put(5, 1)
            val stride = if (wide) 56 else 32
            address(if (wide) 32 else 28, 64)
            buf.putShort(if (wide) 54 else 42, stride.toShort())
            buf.putShort(if (wide) 56 else 44, 2)
            buf.putInt(64, 1)
            address(64 + word * 2, 4096)
            address(64 + word * 4, 512)
            val dynamic = 64 + stride
            buf.putInt(dynamic, 2)
            address(dynamic + word, 256)
            address(dynamic + 4 * word, 6 * word)
            address(256, 1)
            address(256 + word, 1)
            address(256 + 2 * word, 5)
            address(256 + 3 * word, 4096 + 384)
            buf.position(385)
            buf.put("libunity.so".toByteArray())
            file.writeBytes(buf.array())
            assertEquals(listOf("libunity.so"), ElfInfo.needed(file))
            file.writeBytes(buf.array().copyOf(40))
            assertEquals(emptyList<String>(), ElfInfo.needed(file))
        } finally {
            file.delete()
        }
    }
}
