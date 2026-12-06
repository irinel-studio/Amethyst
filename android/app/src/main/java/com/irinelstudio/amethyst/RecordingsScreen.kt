package com.irinelstudio.amethyst

import android.content.ContentUris
import android.content.Context
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import android.view.ViewGroup
import android.widget.MediaController
import android.widget.VideoView
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.text.DateFormat
import java.util.Date
import java.util.Locale

/** Um vídeo gravado pelo próprio Amethyst. */
data class Recording(
    val uri: Uri,
    val name: String,
    val dateMs: Long,
    val durationMs: Long,
    val sizeBytes: Long,
    val file: File? = null // só nos Androids antigos (sem MediaStore por pasta)
)

/** Lista e apaga os vídeos que o gravador interno salvou (Movies/Amethyst). */
object RecordingStore {
    private const val FOLDER = "Amethyst"

    fun list(ctx: Context): List<Recording> {
        val out = ArrayList<Recording>()
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                val proj = arrayOf(
                    MediaStore.Video.Media._ID,
                    MediaStore.Video.Media.DISPLAY_NAME,
                    MediaStore.Video.Media.DATE_ADDED,
                    MediaStore.Video.Media.DURATION,
                    MediaStore.Video.Media.SIZE
                )
                val sel = "${MediaStore.Video.Media.RELATIVE_PATH} LIKE ? AND ${MediaStore.Video.Media.DISPLAY_NAME} LIKE ?"
                val args = arrayOf("${Environment.DIRECTORY_MOVIES}/$FOLDER%", "Amethyst-%")
                ctx.contentResolver.query(
                    MediaStore.Video.Media.EXTERNAL_CONTENT_URI, proj, sel, args,
                    "${MediaStore.Video.Media.DATE_ADDED} DESC"
                )?.use { c ->
                    while (c.moveToNext()) {
                        val id = c.getLong(0)
                        out.add(
                            Recording(
                                uri = ContentUris.withAppendedId(MediaStore.Video.Media.EXTERNAL_CONTENT_URI, id),
                                name = c.getString(1) ?: "Vídeo",
                                dateMs = c.getLong(2) * 1000L,
                                durationMs = c.getLong(3),
                                sizeBytes = c.getLong(4)
                            )
                        )
                    }
                }
            } else {
                val dir = ctx.getExternalFilesDir(Environment.DIRECTORY_MOVIES) ?: ctx.filesDir
                dir.listFiles { f -> f.isFile && f.name.startsWith("Amethyst-") && f.name.endsWith(".mp4") }
                    ?.sortedByDescending { it.lastModified() }
                    ?.forEach { f ->
                        out.add(Recording(Uri.fromFile(f), f.name, f.lastModified(), 0L, f.length(), f))
                    }
            }
        } catch (_: Exception) {
        }
        return out
    }

    /** Devolve true se o vídeo foi apagado. */
    fun delete(ctx: Context, r: Recording): Boolean = try {
        if (r.file != null) r.file.delete()
        else ctx.contentResolver.delete(r.uri, null, null) > 0
    } catch (_: Exception) {
        // Arquivo de uma instalação anterior do app: o Android não deixa apagar sem pedir à galeria.
        false
    }
}

private fun fmtDuration(ms: Long): String {
    val s = (ms / 1000L).toInt()
    return String.format(Locale.getDefault(), "%d:%02d", s / 60, s % 60)
}

private fun fmtSize(b: Long): String {
    val mb = b / (1024f * 1024f)
    return if (mb >= 1f) String.format(Locale.getDefault(), "%.1f MB", mb)
    else String.format(Locale.getDefault(), "%d KB", (b / 1024L).coerceAtLeast(1L))
}

/** Tela "Gravações": lista, assiste dentro do app e exclui os vídeos gravados. */
@Composable
fun RecordingsModal(
    onToast: (String) -> Unit,
    onClose: () -> Unit
) {
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()
    var items by remember { mutableStateOf<List<Recording>>(emptyList()) }
    var loaded by remember { mutableStateOf(false) }
    var playing by remember { mutableStateOf<Recording?>(null) }
    var confirmDelete by remember { mutableStateOf<Recording?>(null) }

    fun reload() {
        scope.launch {
            items = withContext(Dispatchers.IO) { RecordingStore.list(ctx) }
            loaded = true
        }
    }
    LaunchedEffect(Unit) { reload() }

    fun doDelete(r: Recording) {
        scope.launch {
            val ok = withContext(Dispatchers.IO) { RecordingStore.delete(ctx, r) }
            if (ok) {
                onToast("Vídeo excluído")
                if (playing?.uri == r.uri) playing = null
            } else {
                onToast("Não consegui excluir. Apague pela galeria")
            }
            reload()
        }
    }

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xD9050309).t())
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        val panelW = if (maxWidth > 760.dp) 720.dp else maxWidth * 0.95f
        val shape = RoundedCornerShape(24.dp)
        Column(
            modifier = Modifier
                .width(panelW)
                .fillMaxHeight(0.92f)
                .clip(shape)
                .background(Amy.Panel)
                .border(1.dp, Amy.Stroke, shape)
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column {
                    Text("Gravações", color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold)
                    Text(
                        if (items.isEmpty()) "Vídeos gravados pelo Amethyst" else "${items.size} vídeo(s) · Movies/Amethyst",
                        color = Amy.TextDim, fontSize = 11.sp
                    )
                }
                RecBtn("Fechar", Amy.SurfaceHi, Amy.Text) { onClose() }
            }

            if (loaded && items.isEmpty()) {
                Box(Modifier.fillMaxWidth().weight(1f), contentAlignment = Alignment.Center) {
                    Text(
                        "Nenhuma gravação ainda.\nLigue \"Gravar vídeo\" no menu do jogo para começar.",
                        color = Amy.TextDim, fontSize = 13.sp
                    )
                }
            } else {
                LazyColumn(
                    modifier = Modifier.fillMaxWidth().weight(1f),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    items(items, key = { it.uri.toString() }) { r ->
                        val dateTxt = remember(r.dateMs) {
                            DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(Date(r.dateMs))
                        }
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(14.dp))
                                .background(Amy.Surface)
                                .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(14.dp))
                                .clickable { playing = r }
                                .padding(horizontal = 14.dp, vertical = 10.dp),
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                                Text(
                                    r.name.removePrefix("Amethyst-").removeSuffix(".mp4"),
                                    color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium,
                                    maxLines = 1, overflow = TextOverflow.Ellipsis
                                )
                                val dur = if (r.durationMs > 0) "${fmtDuration(r.durationMs)} · " else ""
                                Text("$dur${fmtSize(r.sizeBytes)} · $dateTxt", color = Amy.TextDim, fontSize = 11.sp)
                            }
                            RecBtn("Assistir", Amy.Accent, Color.White) { playing = r }
                            RecBtn("Excluir", Color(0x33FF4D5E), Color(0xFFFF7A86)) { confirmDelete = r }
                        }
                    }
                }
            }
        }

        // Player dentro do app
        playing?.let { r ->
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color(0xF2000000))
                    .clickable(
                        interactionSource = remember { MutableInteractionSource() },
                        indication = null,
                        onClick = {}
                    )
                    .padding(12.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        r.name.removePrefix("Amethyst-").removeSuffix(".mp4"),
                        color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Bold,
                        maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f)
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        RecBtn("Excluir", Color(0x33FF4D5E), Color(0xFFFF7A86)) { confirmDelete = r }
                        RecBtn("Voltar", Amy.SurfaceHi, Amy.Text) { playing = null }
                    }
                }
                AndroidView(
                    modifier = Modifier.fillMaxWidth().weight(1f),
                    factory = { c ->
                        val container = android.widget.FrameLayout(c)
                        val vv = VideoView(c).apply {
                            layoutParams = android.widget.FrameLayout.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT,
                                ViewGroup.LayoutParams.MATCH_PARENT,
                                android.view.Gravity.CENTER
                            )
                            val mc = MediaController(c)
                            mc.setAnchorView(container)
                            setMediaController(mc)
                            setVideoURI(r.uri)
                            setOnPreparedListener { it.isLooping = false; start() }
                            setOnErrorListener { _, _, _ ->
                                onToast("Não consegui abrir o vídeo")
                                true
                            }
                        }
                        container.addView(vv)
                        container
                    },
                    onRelease = { v ->
                        (v.getChildAt(0) as? VideoView)?.stopPlayback()
                    }
                )
            }
        }

        // Confirmação de exclusão
        confirmDelete?.let { r ->
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color(0xB3000000))
                    .clickable(
                        interactionSource = remember { MutableInteractionSource() },
                        indication = null,
                        onClick = { confirmDelete = null }
                    ),
                contentAlignment = Alignment.Center
            ) {
                Column(
                    modifier = Modifier
                        .width(320.dp)
                        .clip(RoundedCornerShape(18.dp))
                        .background(Amy.Panel)
                        .border(1.dp, Amy.Stroke, RoundedCornerShape(18.dp))
                        .clickable(
                            interactionSource = remember { MutableInteractionSource() },
                            indication = null,
                            onClick = {}
                        )
                        .padding(18.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Text("Excluir este vídeo?", color = Amy.Text, fontSize = 16.sp, fontWeight = FontWeight.ExtraBold)
                    Text(
                        r.name.removePrefix("Amethyst-").removeSuffix(".mp4") + "\nEssa ação não pode ser desfeita.",
                        color = Amy.TextDim, fontSize = 12.sp
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        Box(Modifier.weight(1f)) { RecBtn("Cancelar", Amy.SurfaceHi, Amy.Text, fill = true) { confirmDelete = null } }
                        Box(Modifier.weight(1f)) {
                            RecBtn("Excluir", Color(0xFFD93A4C), Color.White, fill = true) {
                                confirmDelete = null
                                doDelete(r)
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun RecBtn(text: String, bg: Color, fg: Color, fill: Boolean = false, onClick: () -> Unit) {
    Box(
        modifier = (if (fill) Modifier.fillMaxWidth() else Modifier)
            .clip(RoundedCornerShape(10.dp))
            .background(bg)
            .clickable { onClick() }
            .padding(horizontal = 14.dp, vertical = 9.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(text, color = fg, fontWeight = FontWeight.SemiBold, fontSize = 12.sp, maxLines = 1)
    }
}
