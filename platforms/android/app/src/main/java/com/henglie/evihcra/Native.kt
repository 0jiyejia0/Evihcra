package com.henglie.evihcra

object Native {
    init { System.loadLibrary("evihcra_android") }
    external fun text(key: String, language: String): String
    external fun currentLocalTime(): String
    external fun cancel()
    external fun parseByteSize(text: String): Long
    external fun execute(paths: Array<String>, output: String, format: String, codec: String,
        encryption: String, password: String, target: Double, maximum: Boolean,
        write: Boolean, language: String, level: Int = 11,
        mtimeMode: String = "source", customMtime: String = "", targetBytes: Long = 0L): String
}
