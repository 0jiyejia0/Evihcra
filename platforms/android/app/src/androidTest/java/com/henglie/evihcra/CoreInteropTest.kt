package com.henglie.evihcra

import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File
import java.util.zip.GZIPInputStream
import java.util.zip.InflaterInputStream
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream
import java.util.zip.ZipEntry

@RunWith(AndroidJUnit4::class)
class CoreInteropTest {
    @Test fun nativeOutputsAndUnicode() {
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        val root = File(context.cacheDir.canonicalFile, "native-interop").apply { mkdirs() }
        try {
            val input = File(root, "测试 😀.bin")
            val original = ByteArray(65537) { (it % 251).toByte() }
            input.writeBytes(original)
            for (format in listOf("zip", "gzip", "zlib")) {
                for (maximum in listOf(false, true)) {
                    val output = File(root, "$format-$maximum.$format")
                    val json = JSONObject(Native.execute(arrayOf(input.path), output.path, format,
                        "deflate", "none", "", 300.0, maximum, true, "en"))
                    assertTrue(json.toString(), json.getBoolean("ok"))
                    assertEquals(output.length(), json.getLong("archive_bytes"))
                    val restored = when (format) {
                        "zip" -> ZipFile(output).use { z -> z.getInputStream(z.entries().nextElement()).use { it.readBytes() } }
                        "gzip" -> GZIPInputStream(output.inputStream()).use { it.readBytes() }
                        else -> InflaterInputStream(output.inputStream()).use { it.readBytes() }
                    }
                    assertArrayEquals(original, restored)
                }
            }
            val byteValues = File(root, "alphabet.bin").apply { writeBytes(ByteArray(256) { it.toByte() }) }
            for ((level, size) in listOf(8 to 160545L, 9 to 191556L, 10 to 245729L, 11 to 246004L)) {
                val output = File(root, "level-$level.br")
                val info = JSONObject(Native.execute(arrayOf(byteValues.path), output.path,
                    "br", "bloatli", "none", "", 300.0, true, true, "en", level))
                assertTrue(info.toString(), info.getBoolean("ok"))
                assertEquals(size, output.length())
                assertEquals(level, info.getJSONArray("streams").getJSONObject(0).getInt("quality"))
            }
            for (lang in listOf("zh", "en", "ja", "ko", "fr", "ru", "ar", "tr")) {
                assertNotEquals("settings", Native.text("settings", lang))
                assertTrue(Native.text("help", lang).contains("--target"))
                val error = JSONObject(Native.execute(emptyArray(), File(root, "empty.zip").path,
                    "zip", "deflate", "none", "", 300.0, false, true, lang))
                assertEquals("input_required", error.getString("error"))
                assertEquals(Native.text("input_required", lang), error.getString("message"))
            }
            val document = File(root, "original.docx")
            val parts = listOf("[Content_Types].xml", "_rels/.rels", "word/document.xml")
            ZipOutputStream(document.outputStream()).use { zip ->
                for (name in parts) {
                    zip.putNextEntry(ZipEntry(name)); zip.write(original); zip.closeEntry()
                }
            }
            val output = File(root, "rewritten.docx")
            val json = JSONObject(Native.execute(arrayOf(document.path), output.path, "docx",
                "deflate", "none", "", 300.0, false, true, "en"))
            assertTrue(json.toString(), json.getBoolean("ok"))
            ZipFile(output).use { zip -> parts.forEach { name -> assertArrayEquals(original, zip.getInputStream(zip.getEntry(name)).use { it.readBytes() }) } }
        } finally { root.deleteRecursively() }
    }
}
