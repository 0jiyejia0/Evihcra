package com.henglie.evihcra

import android.app.Application
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.documentfile.provider.DocumentFile
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import androidx.lifecycle.viewmodel.compose.viewModel
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File
import java.util.Locale
import java.util.UUID
import java.util.concurrent.atomic.AtomicBoolean
import java.io.InputStream
import java.io.OutputStream
import java.util.concurrent.CancellationException

class WorkModel(application: Application) : AndroidViewModel(application) {
    private val context = application
    private val prefs = context.getSharedPreferences("appearance", 0)
    val directory = File(context.cacheDir.canonicalFile, "task-${UUID.randomUUID()}").apply { mkdirs() }
    var paths by mutableStateOf(listOf<File>())
    var busy by mutableStateOf(false)
    private fun systemLanguage(): String {
        val tag = Locale.getDefault().language.lowercase(Locale.ROOT)
        return when (tag) {
            "zh", "en", "ja", "ko", "fr", "ru", "ar", "tr" -> tag
            "cn", "ch" -> "zh"
            "jp" -> "ja"
            "kr" -> "ko"
            else -> "en"
        }
    }
    var language by mutableStateOf(prefs.getString("language", null) ?: systemLanguage())
    var theme by mutableStateOf(prefs.getString("theme", "system") ?: "system")
    var format by mutableStateOf("zip")
    var codec by mutableStateOf("deflate")
    var level by mutableStateOf(11)
    var encryption by mutableStateOf("none")
    var target by mutableStateOf("300")
    var targetUnit by mutableStateOf("%")
    private var savedRatio = "300"
    private var savedSize = "10"
    var maximum by mutableStateOf(false)
    private var inactiveMaximum = true
    var password by mutableStateOf("")
    var mtimeMode by mutableStateOf("source")
    var customMtime by mutableStateOf("")
    var result by mutableStateOf<JSONObject?>(null)
    var message by mutableStateOf("")
    var export by mutableStateOf<File?>(null)
    private val cancelled = AtomicBoolean(false)
    fun t(key: String) = Native.text(key, language)
    // Bloatli is the project's Brotli codec; only .br and .tar.br carry a level.
    fun bloatli() = format == "br" || format == "tar.br"
    fun hasMtime() = format !in listOf("zlib", "xz", "bz2", "br")
    fun usingSize() = targetUnit != "%"
    fun chooseTargetUnit(next: String) {
        if ((next != "%") != usingSize()) {
            if (next != "%") {
                savedRatio = target
                target = savedSize
            } else {
                savedSize = target
                target = savedRatio
            }
        }
        targetUnit = next
        result = null
    }
    fun chooseFormat(next: String) {
        if (bloatli() != (next == "br" || next == "tar.br")) {
            val previous = maximum
            maximum = inactiveMaximum
            inactiveMaximum = previous
        }
        format = next
        encryption = "none"
        password = ""
        result = null
    }
    fun preferences() { prefs.edit().putString("language", language).putString("theme", theme).apply() }
    fun changeLanguage(value: String) {
        language = value
        preferences()
        result?.let {
            message = if (it.optBoolean("ok")) t(if (it.optBoolean("written")) "done" else "planned")
                      else t(it.optString("error", "filesystem"))
        }
    }
    fun cancel() { cancelled.set(true); Native.cancel() }
    private fun copyBytes(input: InputStream, output: OutputStream) {
        val bytes = ByteArray(65536)
        while (true) {
            if (cancelled.get()) throw CancellationException(t("cancelled"))
            val n = input.read(bytes)
            if (n < 0) break
            output.write(bytes, 0, n)
        }
    }
    private fun safeName(name: String) = name.takeIf { it.isNotBlank() && it != "." && it != ".." &&
        !it.contains('/') && !it.contains('\\') } ?: error(t("name"))
    private fun copy(document: DocumentFile, to: File) {
        if (document.isDirectory) {
            check(to.mkdirs()) { t("write") }
            document.listFiles().forEach { copy(it, File(to, safeName(it.name ?: ""))) }
        } else {
            context.contentResolver.openInputStream(document.uri).use { input ->
                checkNotNull(input) { t("read") }
                to.outputStream().use { copyBytes(input, it) }
            }
            val lastMod = document.lastModified()
            if (lastMod > 0L) to.setLastModified(lastMod)
        }
    }
    fun add(uris: List<Uri>, tree: Boolean = false) {
        if (busy) return
        cancelled.set(false)
        busy = true
        message = t("working")
        viewModelScope.launch {
            try {
                val added = withContext(Dispatchers.IO) {
                    val owned = mutableListOf<File>()
                    try { uris.map { uri ->
                        val doc = if (tree) DocumentFile.fromTreeUri(context, uri) else DocumentFile.fromSingleUri(context, uri)
                        checkNotNull(doc) { t("read") }
                        val parent = File(directory, UUID.randomUUID().toString()).apply { mkdirs() }
                        owned += parent
                        File(parent, safeName(doc.name ?: "")).also { copy(doc, it) }
                    } } catch (e: Exception) { owned.forEach { it.deleteRecursively() }; throw e }
                }
                paths = paths + added
                result = null
                message = ""
            } catch (e: Exception) { message = e.message ?: t("read") }
            finally { busy = false }
        }
    }
    fun clear() {
        if (busy) return
        paths.forEach { it.parentFile?.deleteRecursively() }
        paths = emptyList(); result = null; message = ""
    }
    fun run(write: Boolean) {
        if (busy) return
        val ratio: Double
        val targetBytes: Long
        if (maximum) {
            ratio = 300.0
            targetBytes = 0L
        } else if (usingSize()) {
            val parsed = Native.parseByteSize("${target.trim()} $targetUnit")
            if (parsed == -2L) {
                message = t("size_overflow")
                return
            }
            if (parsed <= 0L) {
                message = t("number")
                return
            }
            ratio = 300.0
            targetBytes = parsed
        } else {
            val parsed = target.toDoubleOrNull()
            if (parsed == null || !parsed.isFinite() || parsed <= 0) {
                message = t("number")
                return
            }
            ratio = parsed
            targetBytes = 0L
        }
        cancelled.set(false)
        busy = true; message = t("working"); result = null
        val output = File(directory, "archive-${UUID.randomUUID()}.$format")
        viewModelScope.launch {
            try {
                val response = withContext(Dispatchers.IO) {
                    if (cancelled.get()) throw CancellationException(t("cancelled"))
                    Native.execute(paths.map { it.absolutePath }.toTypedArray(), output.absolutePath,
                        format, if (format == "7z") codec else if (bloatli()) "bloatli" else "deflate",
                        encryption, password, ratio, maximum, write, language, level,
                        if (hasMtime()) mtimeMode else "source",
                        if (hasMtime() && mtimeMode == "custom") customMtime else "", targetBytes)
                }
                val json = JSONObject(response)
                result = json
                message = if (json.getBoolean("ok")) t(if (write) "done" else "planned") else json.getString("message")
                if (write && json.getBoolean("ok")) export = output
            } catch (e: Exception) { message = e.message ?: t("filesystem") }
            finally { password = ""; busy = false }
        }
    }
    fun save(uri: Uri?) {
        val output = export ?: return
        export = null
        if (uri == null) { output.delete(); return }
        cancelled.set(false)
        busy = true
        viewModelScope.launch {
            try {
                withContext(Dispatchers.IO) {
                    context.contentResolver.openOutputStream(uri, "wt").use { sink ->
                        checkNotNull(sink) { t("write") }
                        output.inputStream().use { copyBytes(it, sink) }
                    }
                }
                message = t("done")
            } catch (e: Exception) {
                DocumentFile.fromSingleUri(context, uri)?.delete()
                message = e.message ?: t("write")
            } finally { output.delete(); busy = false }
        }
    }
    override fun onCleared() { cancel(); password = ""; super.onCleared() }
}

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent { App() }
    }
}

@Composable private fun Choice(label: String, selected: String, options: List<Pair<String, String>>,
    enabled: Boolean, change: (String) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        OutlinedButton(onClick = { open = true }, enabled = enabled, modifier = Modifier.fillMaxWidth()) {
            Text("$label: ${options.firstOrNull { it.first == selected }?.second ?: selected}")
        }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            options.forEach { (code, title) -> DropdownMenuItem(text = { Text(title) }, onClick = { change(code); open = false }) }
        }
    }
}

@Composable private fun App(vm: WorkModel = viewModel()) {
    val dark = vm.theme == "dark" || vm.theme == "system" && isSystemInDarkTheme()
    val languages = listOf("zh" to "简体中文", "ja" to "日本語", "ko" to "한국어", "en" to "English",
        "fr" to "Français", "ru" to "Русский", "ar" to "العربية", "tr" to "Türkçe")
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { vm.add(it) }
    val tree = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { if (it != null) vm.add(listOf(it), true) }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { vm.save(it) }
    LaunchedEffect(vm.export) { vm.export?.let { save.launch("Evihcra.${vm.format}") } }
    MaterialTheme(colorScheme = if (dark) darkColorScheme() else lightColorScheme()) {
        CompositionLocalProvider(LocalLayoutDirection provides if (vm.language == "ar") LayoutDirection.Rtl else LayoutDirection.Ltr) {
            Surface(modifier = Modifier.fillMaxSize()) {
                Column(modifier = Modifier.safeDrawingPadding().verticalScroll(rememberScrollState()).padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("Evihcra ${BuildConfig.VERSION_NAME}", style = MaterialTheme.typography.titleLarge)
                    Choice(vm.t("language"), vm.language, languages, !vm.busy) { vm.changeLanguage(it) }
                    Choice(vm.t("theme_label"), vm.theme, listOf("system", "light", "dark").map { it to vm.t(it) }, !vm.busy) { vm.theme = it; vm.preferences() }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(onClick = { pick.launch(arrayOf("*/*")) }, enabled = !vm.busy) { Text(vm.t("add_files")) }
                        OutlinedButton(onClick = { tree.launch(null) }, enabled = !vm.busy) { Text(vm.t("add_folder")) }
                    }
                    vm.paths.forEach { Text(it.name) }
                    TextButton(onClick = { vm.clear() }, enabled = !vm.busy && vm.paths.isNotEmpty()) { Text(vm.t("clear")) }
                    Choice(vm.t("format_short"), vm.format,
                        listOf("zip", "7z", "gzip", "zlib", "xz", "tar.gz", "tar.xz", "tar.zlib", "docx", "xlsx", "pptx").map { it to it } +
                            listOf("br" to "Bloatli (.br)", "tar.br" to "TAR + Bloatli (.tar.br)"), !vm.busy) {
                        vm.chooseFormat(it)
                    }
                    if (vm.format == "7z") Choice(vm.t("codec_short"), vm.codec,
                        listOf("deflate", "lzma2").map { it to it }, !vm.busy) { vm.codec = it }
                    if (vm.bloatli()) Choice(vm.t("bloatli_level"), vm.level.toString(),
                        (0..11).map { it.toString() to it.toString() }, !vm.busy) {
                            vm.level = it.toIntOrNull() ?: 11; vm.result = null }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                        OutlinedTextField(vm.target, { vm.target = it; vm.result = null },
                            label = { Text(vm.t(if (vm.usingSize()) "target_size_label" else "target_label")) },
                            singleLine = true, enabled = !vm.busy && !vm.maximum, modifier = Modifier.weight(1f))
                        var unitsOpen by remember { mutableStateOf(false) }
                        Box {
                            OutlinedButton(onClick = { unitsOpen = true }, enabled = !vm.busy && !vm.maximum) {
                                Text(vm.targetUnit)
                            }
                            DropdownMenu(expanded = unitsOpen, onDismissRequest = { unitsOpen = false }) {
                                for (unit in listOf("%", "B", "KiB", "MiB", "GiB", "KB", "MB", "GB")) {
                                    DropdownMenuItem(text = { Text(unit) }, onClick = {
                                        vm.chooseTargetUnit(unit)
                                        unitsOpen = false
                                    })
                                }
                            }
                        }
                    }
                    Row { Checkbox(vm.maximum, { vm.maximum = it }, enabled = !vm.busy); Text(vm.t("maximum")) }
                    Text(vm.t(if (vm.usingSize()) "size_brief" else "ratio_brief"))
                    if (vm.format in listOf("zip", "7z")) Choice(vm.t("encryption_label"), vm.encryption,
                        (if (vm.format == "zip") listOf("none", "aes256", "zipcrypto") else listOf("none", "aes256"))
                            .map { it to if (it == "none") vm.t("none") else it }, !vm.busy) { vm.encryption = it; vm.password = "" }
                    if (vm.encryption != "none") OutlinedTextField(vm.password, { vm.password = it },
                        label = { Text(vm.t("password_label")) }, visualTransformation = PasswordVisualTransformation(),
                        singleLine = true, enabled = !vm.busy, modifier = Modifier.fillMaxWidth())
                    if (vm.hasMtime()) {
                        Choice(vm.t("mtime_short"), vm.mtimeMode,
                            listOf("source" to vm.t("mtime_source"), "now" to vm.t("mtime_now"),
                                "custom" to vm.t("mtime_custom"), "fixed" to vm.t("mtime_fixed")),
                            !vm.busy) {
                            vm.mtimeMode = it
                            if (it == "custom" && vm.customMtime.isBlank()) vm.customMtime = Native.currentLocalTime()
                            vm.result = null
                        }
                        if (vm.mtimeMode == "custom") OutlinedTextField(vm.customMtime, { vm.customMtime = it; vm.result = null },
                            label = { Text(vm.t("mtime_custom_short")) },
                            placeholder = { Text("YYYY-MM-DD HH:MM:SS") },
                            singleLine = true, enabled = !vm.busy, modifier = Modifier.fillMaxWidth())
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedButton(onClick = { vm.run(false) }, enabled = !vm.busy && vm.paths.isNotEmpty()) { Text(vm.t("preview_short")) }
                        Button(onClick = { vm.run(true) }, enabled = !vm.busy && vm.paths.isNotEmpty()) { Text(vm.t("create")) }
                    }
                    if (vm.busy) { LinearProgressIndicator(modifier = Modifier.fillMaxWidth()); TextButton(onClick = { vm.cancel() }) { Text(vm.t("cancel")) } }
                    Text(vm.message)
                    vm.result?.takeIf { it.optBoolean("ok") }?.let { result ->
                        Text("${vm.t("original_short")}: ${result.getLong("source_bytes")} B")
                        Text("${vm.t("archive_size")}: ${result.getLong("archive_bytes")} B")
                        val ratio = if (result.isNull("ratio_percent")) vm.t("not_applicable")
                            else "${result.get("ratio_percent")}%"
                        Text("${vm.t("actual_ratio")}: $ratio")
                        if (!result.isNull("error_bytes")) {
                            val diff = result.getLong("error_bytes")
                            Text("${vm.t("difference")}: ${if (diff >= 0) "+" else ""}$diff B")
                        }
                    }
                    TextButton(onClick = { vm.message = vm.t("ui_help") }) { Text(vm.t("help_menu")) }
                }
            }
        }
    }
}
