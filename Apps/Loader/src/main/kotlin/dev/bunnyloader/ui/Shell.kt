package dev.bunnyloader.ui

import android.content.Context
import android.net.Uri
import androidx.compose.runtime.getValue
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.asImageBitmap
import dev.bunnyloader.mods.Catalog
import dev.bunnyloader.mods.CatalogProgress
import dev.bunnyloader.mods.CatalogSnapshot
import dev.bunnyloader.mods.ModManifest
import dev.bunnyloader.mods.ModOrder
import dev.bunnyloader.mods.ModRepository
import dev.bunnyloader.mods.RemoteCatalog
import dev.bunnyloader.mods.compareVersions
import dev.bunnyloader.mods.networkMessage
import dev.bunnyloader.mods.UpdateNotice
import dev.bunnyloader.mods.dueModUpdates
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext

/**
 * O estado que as quatro abas compartilham.
 *
 * Instalado e ligado são conjuntos de id observáveis, recalculados a cada
 * mudança, em vez de cada tela perguntar ao disco quando bem entende: assim a
 * lista de Pacotes e o botão da ficha do mod nunca discordam.
 */
class Shell(context: Context) {
    val catalog = Catalog(context)

    // Estados de lista vivem no Shell (não na composição da aba): abrir o
    // detalhe de um mod ou trocar de aba desmonta a aba, e voltar não pode
    // resetar o scroll para o topo.
    val packagesListState = androidx.compose.foundation.lazy.LazyListState()
    val steamListState = androidx.compose.foundation.lazy.LazyListState()
    private val repo by lazy { ModRepository(context) }
    val modSources = dev.bunnyloader.mods.ModSources(
        java.io.File(context.getExternalFilesDir(null) ?: context.filesDir, "ModSources"),
        { context.assets.open("templates/basic-sword.png") },
    )
    private val sourceBuilds = java.io.File(context.cacheDir, "ModBuilds")
    private val sourceContext = context.applicationContext
    val sourceLocations = dev.bunnyloader.mods.SourceLocations(sourceContext, modSources).apply {
        trees = Prefs(sourceContext).sourceTrees
    }
    var sourceFolders by mutableStateOf(sourceLocations.locations)
        private set
    var sourceProjects by mutableStateOf(emptyList<dev.bunnyloader.mods.ModSources.Project>())
        private set
    var sourceBusy by mutableStateOf(false)
        private set
    var sourceMessage by mutableStateOf<String?>(null)
        private set

    fun sourceTask(operation: () -> String) {
        if (sourceBusy) return
        sourceBusy = true
        sourceMessage = null
        scope.launch {
            try {
                sourceMessage = withContext(Dispatchers.IO) { operation() }
                sourceProjects = withContext(Dispatchers.IO) { sourceLocations.list() }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                sourceMessage = tr("Failed", e.message)
            } finally {
                sourceBusy = false
            }
        }
    }

    fun refreshSources() = sourceTask { "" }

    fun addSourceFolder(uri: Uri) {
        sourceTask {
            try {
                sourceContext.contentResolver.takePersistableUriPermission(uri,
                    android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION or android.content.Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
            } catch (e: Exception) {
                throw IllegalArgumentException(tr("FolderPermissionFailed"), e)
            }
            sourceLocations.validateTree(uri)
            val updated = Prefs(sourceContext).sourceTrees + uri.toString()
            Prefs(sourceContext).sourceTrees = updated
            sourceLocations.trees = updated
            val folders = sourceLocations.locations
            scope.launch { sourceFolders = folders }
            tr("SourceLocationAdded")
        }
    }

    fun removeSourceFolder(id: String) {
        if (id.isEmpty()) return
        sourceTask {
            val updated = Prefs(sourceContext).sourceTrees - id
            Prefs(sourceContext).sourceTrees = updated
            sourceLocations.trees = updated
            val folders = sourceLocations.locations
            scope.launch { sourceFolders = folders }
            // Removing a scan root does not delete its files.
            runCatching {
                sourceContext.contentResolver.releasePersistableUriPermission(Uri.parse(id),
                    android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION or android.content.Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
            }
            tr("SourceLocationRemoved")
        }
    }

    fun sourceFolderUri(key: String): Uri = sourceLocations.folderUri(key)

    fun createSource(
        id: String,
        name: String,
        author: String,
        basicSword: String = "",
        language: String = UiLocalization.language,
        location: String = "",
        onCreated: (String) -> Unit,
    ) {
        sourceTask {
            val project = sourceLocations.create(id.trim(), name.trim(), author.trim(), basicSword.trim(), language, location)
            scope.launch { onCreated(project.key) }
            tr("ProjectCreated")
        }
    }

    fun buildSource(key: String, install: Boolean, destination: Uri? = null) {
        if (sourceBusy) return
        sourceBusy = true
        sourceMessage = null
        scope.launch {
            try {
                val (result, outputPath) = installLock.withLock {
                    require(!install || (pendingUpdate == null && importProgress == null)) {
                        tr("WaitForImport")
                    }
                    withContext(Dispatchers.IO) {
                        val output = java.io.File(sourceBuilds, "source-${java.util.UUID.randomUUID()}.bl")
                        try {
                            val manifest = sourceLocations.build(key, output)
                            if (destination != null) {
                                requireNotNull(sourceContext.contentResolver.openOutputStream(destination, "wt")) {
                                    "não consegui criar o arquivo"
                                }.use { target -> output.inputStream().use { it.copyTo(target) } }
                            }
                            if (install) {
                                repo.import(output).getOrThrow()
                                if (Prefs(sourceContext).enableOnInstall) repo.setEnabled(manifest.uid, true)
                            }
                            manifest to output.absolutePath
                        } finally {
                            if (install || destination != null) output.delete()
                        }
                    }
                }
                sourceProjects = withContext(Dispatchers.IO) { sourceLocations.list() }
                sourceMessage = if (install) tr("ModBuiltAndInstalled", result.name)
                    else if (destination != null) tr("ModExported", result.name)
                    else tr("PackageCreated", outputPath)
                if (install) rescan()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                sourceMessage = tr("Failed", e.message)
            } finally {
                sourceBusy = false
            }
        }
    }

    var installed by mutableStateOf(emptySet<String>())
        private set
    var enabled by mutableStateOf(emptySet<String>())
        private set
    var entries by mutableStateOf(emptyList<Catalog.Entry>())
        private set
    var refreshingPackages by mutableStateOf(true)
        private set
    var packageError by mutableStateOf<String?>(null)
        private set
    private var refreshRequested = false
    private var refreshRunning = false

    /**
     * Mods que vieram de fora, lidos do disco (bunny_packs), com ícone, capa e
     * imagens do próprio pacote.
     *
     * O catálogo embutido é fixo; um pacote importado não está nele, e sem isto
     * ele instalaria e não apareceria em lugar nenhum.
     *
     * Declarado ANTES do init: Kotlin inicializa na ordem do arquivo, e o
     * `refresh()` do init escrevia num campo que ainda era nulo.
     */
    var imported by mutableStateOf(emptyList<Catalog.Entry>())
        private set
    var packages by mutableStateOf(emptyList<Catalog.Entry>())
        private set
    var removing by mutableStateOf(emptySet<String>())
        private set
    /** Versão no disco de cada mod instalado, pelo uid: é o que acusa atualização. */
    private var installedVersions by mutableStateOf(emptyMap<String, String>())

    private val remoteCatalog = RemoteCatalog(context, catalog)
    private val scope = MainScope()
    /** Um import por vez: todos desempacotam na mesma pasta temporária. */
    private val installLock = Mutex()
    private val downloadSlots = Semaphore(3)
    /** Arquivos da vitrine online (ícone, capa, ficha): poucos de cada vez. */
    private val fileSlots = Semaphore(2)
    private val filesInFlight = mutableSetOf<String>()
    private val filesLoaded = mutableSetOf<String>()
    private val remoteMedia = StoreMedia()
    private val noticePrefs = context.getSharedPreferences("mod_update_notices", Context.MODE_PRIVATE)
    /** Versão e hora do último aviso de cada mod: "<uid>" e "<uid>@shownAt". */
    private var announced = noticePrefs.all.mapNotNull { (uid, value) ->
        (value as? String)?.let { uid to UpdateNotice(it, noticePrefs.getLong(uid + SHOWN_AT, 0L)) }
    }.toMap()

    /**
     * O que a janela de atualizações mostra. A lista fica parada enquanto ela
     * está aberta: um mod atualizado continua nela, marcado como feito, e a
     * janela só fecha pelo botão.
     */
    var updateNotices by mutableStateOf(emptyList<Catalog.Entry>())
        private set

    /**
     * O catálogo online (RemoteCatalog). O cache é lido fora da thread da UI,
     * antes da busca na rede, para abrir mesmo com muitas vitrines no disco.
     */
    var remote by mutableStateOf(emptyList<Catalog.Entry>())
        private set
    var remoteStatus by mutableStateOf<RemoteStatus>(RemoteStatus.Idle)
        private set
    var remoteProgress by mutableStateOf<CatalogProgress?>(null)
        private set
    /** Os uids do "Em destaque", escolhidos no índice online. */
    var featuredUids by mutableStateOf(emptyList<String>())
        private set
    /** Downloads de cada mod do catálogo online, pelo uid (stats.json). */
    var downloadCounts by mutableStateOf(emptyMap<String, Long>())
        private set
    var popularUids by mutableStateOf(emptyList<String>())
        private set
    private var remoteFetchedAt = 0L
    private var remoteCacheLoaded = false

    /** Progresso (0..1) de cada download em andamento, pelo uid. */
    var downloads by mutableStateOf(emptyMap<String, Float>())
        private set
    /** O último erro de download de cada mod, para a ficha mostrar no lugar do botão. */
    var downloadErrors by mutableStateOf(emptyMap<String, String>())
        private set

    init {
        scope.launch {
            try {
                entries = installLock.withLock {
                    withContext(Dispatchers.IO) {
                        catalog.seedOnFirstRun()
                        catalog.refreshInstalledOnUpdate()
                        catalog.seedBench()
                        catalog.entries
                    }
                }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                packageError = e.message ?: tr("PackagesPrepareFailed")
            }
            rescan()
        }
    }

    fun close() = scope.cancel()

    /**
     * O que dá para instalar: os embutidos e o catálogo online, por nome. Um
     * mod que está nos dois aparece uma vez só, o embutido.
     */
    private val mergedCatalog = derivedStateOf {
        val builtIn = entries.map { it.uid }.toSet()
        (entries + remote.filter { it.uid !in builtIn }).sortedBy { TerrariaTags.plain(it.manifest.nameFor(UiLocalization.language)).lowercase() }
    }
    val catalogEntries: List<Catalog.Entry> get() = mergedCatalog.value
    fun entry(uid: String) = entries.firstOrNull { it.uid == uid }
        ?: imported.firstOrNull { it.uid == uid }
        ?: remote.firstOrNull { it.uid == uid }?.let(::mediaEntry)

    /** File arrival updates only consumers of this uid, not the search/catalog index. */
    fun mediaEntry(entry: Catalog.Entry): Catalog.Entry = remoteMedia.entryFor(entry)

    /** A versão online, se ela for mais nova que a instalada. */
    fun updateFor(uid: String): Catalog.Entry? {
        val local = installedVersions[uid] ?: return null
        return remote.firstOrNull { it.uid == uid }
            ?.takeIf { compareVersions(it.manifest.version, local) > 0 }
    }

    fun installedVersion(uid: String): String? = installedVersions[uid]

    /** O aviso desta versão já foi atendido: a instalada chegou nela. */
    fun isUpdated(entry: Catalog.Entry): Boolean =
        installedVersions[entry.uid]?.let { compareVersions(it, entry.manifest.version) >= 0 } == true

    /**
     * Chamado quando o popup fica visível, não ao terminar a busca em segundo
     * plano. A hora é o que traz o mesmo aviso de volta (UPDATE_REMIND_MS).
     */
    fun markUpdateNoticesShown() {
        val notices = updateNotices.filterNot(::isUpdated)
        if (notices.isEmpty()) return
        val now = System.currentTimeMillis()
        noticePrefs.edit().apply {
            for (entry in notices) {
                putString(entry.uid, entry.manifest.version)
                putLong(entry.uid + SHOWN_AT, now)
            }
        }.apply()
        announced = announced + notices.associate { it.uid to UpdateNotice(it.manifest.version, now) }
    }

    fun dismissUpdateNotices() {
        updateNotices = emptyList()
    }

    fun updateAllNotices() {
        updateNotices.forEach { entry -> updateFor(entry.uid)?.let(::installRemote) }
    }

    private fun offerUpdateNotices(available: List<Catalog.Entry>) {
        if (updateNotices.isNotEmpty()) return
        val due = dueModUpdates(installedVersions,
            available.associate { it.uid to it.manifest.version }, announced, System.currentTimeMillis())
        updateNotices = available.filter { it.uid in due }.sortedBy { TerrariaTags.plain(it.manifest.nameFor(UiLocalization.language)).lowercase() }
    }

    /**
     * Baixa a lista online. `force` ignora o intervalo: é o botão de tentar de
     * novo. Sem ele, voltar à aba não pede a lista outra vez a cada toque.
     */
    fun refreshRemote(force: Boolean = false) {
        if (!RemoteCatalog.ENABLED || remoteStatus == RemoteStatus.Loading) return
        if (!force && System.currentTimeMillis() - remoteFetchedAt < REMOTE_TTL_MS) return
        remoteStatus = RemoteStatus.Loading
        remoteProgress = null
        scope.launch {
            if (!remoteCacheLoaded) {
                showRemote(withContext(Dispatchers.IO) { remoteCatalog.cached() })
                remoteCacheLoaded = true
            }
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    remoteCatalog.refresh { progress ->
                        scope.launch {
                            if (remoteStatus == RemoteStatus.Loading &&
                                progress.completed >= (remoteProgress?.completed ?: 0)) {
                                remoteProgress = progress
                            }
                        }
                    }
                }
            }
            result.onSuccess {
                showRemote(it)
                remoteFetchedAt = System.currentTimeMillis()
                remoteStatus = RemoteStatus.Ready
                offerUpdateNotices(it.entries)
            }.onFailure {
                remoteStatus = RemoteStatus.Failed(networkMessage(it))
                offerUpdateNotices(remote)
            }
        }
    }

    private fun showRemote(snapshot: CatalogSnapshot) {
        remote = snapshot.entries
        featuredUids = snapshot.featured
        downloadCounts = snapshot.downloads
        popularUids = snapshot.popular
    }

    /**
     * Baixa o pacote, confere o sha256 e instala pelo mesmo import do seletor
     * de arquivos. Roda no escopo do Shell, não da tela: sair da ficha no meio
     * não corta o download.
     */
    fun installRemote(entry: Catalog.Entry) {
        val mod = entry.remote ?: return
        if (mod.uid in downloads) return
        downloads = downloads + (mod.uid to 0f)
        downloadErrors = downloadErrors - mod.uid
        scope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    downloadSlots.withPermit {
                        var shown = -1
                        val file = remoteCatalog.download(mod) { p ->
                            val pct = (p * 100).toInt()
                            if (pct != shown) {
                                shown = pct
                                scope.launch {
                                    if (mod.uid in downloads) downloads = downloads + (mod.uid to p)
                                }
                            }
                        }
                        try {
                            installLock.withLock { repo.import(file).getOrThrow() }
                        } finally {
                            file.delete()
                        }
                    }
                }
            }
            // A versão nova vale já, antes do rescan: sem isto, entre o fim do
            // download e a releitura do disco, o botão "Atualizar" voltava.
            result.onSuccess { installedVersions = installedVersions + (it.uid to it.version) }
            downloads = downloads - mod.uid
            result.onFailure {
                downloadErrors = downloadErrors + (mod.uid to networkMessage(it))
            }
            rescan()
        }
    }

    /**
     * Baixa arquivos da vitrine de um mod online na hora em que eles aparecem:
     * o ícone quando o cartão entra na tela, a capa no destaque, tudo quando a
     * ficha abre. O que já está no cache, ou já está a caminho, não pede de novo.
     */
    fun requestRemoteFiles(uid: String, rels: List<String>) {
        val entry = remote.firstOrNull { it.uid == uid } ?: return
        val mod = entry.remote ?: return
        val prefix = "$uid|${mod.download.sha256}|"
        val missing = rels.distinct().filter {
            it in mod.files && prefix + it !in filesLoaded && prefix + it !in filesInFlight
        }
        if (missing.isEmpty()) return
        val keys = missing.map { prefix + it }
        filesInFlight.addAll(keys)
        scope.launch {
            try {
                val fresh = withContext(Dispatchers.IO) {
                    fileSlots.withPermit { remoteCatalog.ensureFiles(mod, missing) }
                }
                if (fresh != null) {
                    remoteMedia.publish(fresh)
                    filesLoaded.addAll(keys)
                }
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                // A later visit can retry a failed storefront request.
            } finally {
                filesInFlight.removeAll(keys.toSet())
            }
        }
    }

    fun install(entry: Catalog.Entry) {
        if (entry.uid in downloads) return
        downloads = downloads + (entry.uid to 0f)
        downloadErrors = downloadErrors - entry.uid
        scope.launch {
            var shown = -1
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    installLock.withLock {
                        catalog.install(entry) { p ->
                            val pct = (p * 100).toInt()
                            if (pct != shown) {
                                shown = pct
                                scope.launch {
                                    if (entry.uid in downloads) downloads = downloads + (entry.uid to p)
                                }
                            }
                        }
                    }
                }
            }
            downloads = downloads - entry.uid
            result.onFailure {
                downloadErrors = downloadErrors + (entry.uid to (it.message ?: tr("PackagesChangeFailed")))
            }
            rescan()
        }
    }

    /** O import do seletor em andamento: de 0 a 1; null fora dele (a janela de progresso). */
    var importTitle by mutableStateOf<String?>(null)
        private set
    var importIcon by mutableStateOf<androidx.compose.ui.graphics.ImageBitmap?>(null)
        private set
    var importMinimized by mutableStateOf(false)
    private var importChainActive = false

    fun resetImportCard() {
        if (importChainActive) return
        importTitle = null
        importIcon = null
        importMinimized = false
    }

    var importProgress by mutableStateOf<Float?>(null)
        private set

    /** Um pacote de um mod já instalado, esperando a resposta "atualizar?". */
    var pendingUpdate by mutableStateOf<ModRepository.StagedPackage?>(null)
        private set
    var pendingSubpacks by mutableStateOf<ModRepository.StagedPackage?>(null)
        private set
    private var pendingResult: ((Result<List<ModManifest>>) -> Unit)? = null

    private val importBusy: Boolean
        get() = importProgress != null || pendingUpdate != null || pendingSubpacks != null

    fun importPackage(uri: Uri, onResult: (Result<List<ModManifest>>) -> Unit) {
        if (importBusy) {
            onResult(Result.failure(IllegalStateException(tr("ImportBusy"))))
            return
        }
        importTitle = displayName(sourceContext, uri)
        importProgress = 0f
        scope.launch {
            var shown = -1
            val staged = installLock.withLock {
                withContext(Dispatchers.IO) {
                    repo.stage(uri) { p ->
                        val pct = (p * 100).toInt()
                        if (pct != shown) {
                            shown = pct
                            scope.launch { if (importProgress != null) importProgress = p }
                        }
                    }
                }
            }
            handleStaged(staged, onResult)
        }
    }

    // Oficina Steam: estado fora da aba para trocar de página não perder
    // lista/scroll nem disparar nova busca. Paginação só acrescenta IDs novos.
    internal var steamItems by mutableStateOf(emptyList<dev.bunnyloader.mods.SteamWorkshop.Listing>())
        private set
    var steamLoading by mutableStateOf(false)
        private set
    var steamError by mutableStateOf<String?>(null)
        private set
    var steamEnd by mutableStateOf(false)
        private set
    var steamMessage by mutableStateOf<String?>(null)
        private set
    private var steamQuery: String? = null
    private var steamPage = 0
    private var steamGeneration = 0
    private val steamPreviewCache = object : LinkedHashMap<String, androidx.compose.ui.graphics.ImageBitmap>(24, 0.75f, true) {
        override fun removeEldestEntry(
            eldest: MutableMap.MutableEntry<String, androidx.compose.ui.graphics.ImageBitmap>?,
        ): Boolean = size > 24
    }

    fun loadSteam(query: String, reset: Boolean = false) {
        val normalized = query.trim().take(80)
        if (steamLoading) return
        // Sem guarda de "já tem itens": ela bloqueava a página 2 para
        // sempre e a Oficina ficava só com a primeira página. Quem chama
        // sem reset é a paginação ao aproximar do fim da lista.
        if (!reset && steamQuery != null && steamQuery != normalized) return
        // Voltar para a aba com a mesma busca não recarrega nem perde a
        // lista já paginada; reset de verdade é busca nova ou TryAgain
        // com a lista vazia/erro.
        if (reset && steamQuery == normalized && steamItems.isNotEmpty() &&
            steamError == null
        ) return
        if (reset || steamQuery != normalized) {
            steamQuery = normalized
            steamPage = 0
            steamItems = emptyList()
            steamEnd = false
            steamGeneration++
        }
        if (steamEnd) return
        val generation = steamGeneration
        val nextPage = steamPage + 1
        steamLoading = true
        steamError = null
        scope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching { dev.bunnyloader.mods.SteamWorkshop.browse(normalized, nextPage) }
            }
            if (generation != steamGeneration) return@launch
            steamLoading = false
            result.onSuccess { found ->
                steamPage = nextPage
                val known = steamItems.mapTo(HashSet()) { it.id }
                val fresh = found.filter { it.id !in known }
                steamItems = steamItems + fresh
                // Página pública tem 30; filtro de mundos/música reduz. Sem
                // nenhum item novo, parar evita loop de paginação infinita.
                steamEnd = found.isEmpty() || fresh.isEmpty()
            }.onFailure {
                steamError = networkMessage(it)
            }
        }
    }

    internal fun steamPreview(item: dev.bunnyloader.mods.SteamWorkshop.Listing): androidx.compose.ui.graphics.ImageBitmap? =
        synchronized(steamPreviewCache) { steamPreviewCache[item.id] }

    internal suspend fun loadSteamPreview(
        item: dev.bunnyloader.mods.SteamWorkshop.Listing,
    ): androidx.compose.ui.graphics.ImageBitmap? {
        steamPreview(item)?.let { return it }
        if (item.previewUrl.isBlank()) return null
        val bytes = withContext(Dispatchers.IO) {
            dev.bunnyloader.mods.SteamWorkshop.downloadPreview(item.previewUrl)
        } ?: return null
        val bitmap = withContext(Dispatchers.Default) {
            val bounds = android.graphics.BitmapFactory.Options().apply { inJustDecodeBounds = true }
            android.graphics.BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
            if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return@withContext null
            var sample = 1
            while (maxOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= 192) sample *= 2
            val options = android.graphics.BitmapFactory.Options().apply { inSampleSize = sample }
            android.graphics.BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
                ?.let { it.asImageBitmap() }
        } ?: return null
        synchronized(steamPreviewCache) { steamPreviewCache[item.id] = bitmap }
        return bitmap
    }

    internal fun importSteamListing(item: dev.bunnyloader.mods.SteamWorkshop.Listing) {
        if (importBusy) return
        steamMessage = null
        importSteam(item.id) { result ->
            steamMessage = result.fold(
                onSuccess = { tr("SteamImported", item.title) },
                onFailure = { if (it is ImportCancelled) null else tr("Failed", it.message) },
            )
        }
    }


    /** Cola ID/link da Steam Workshop: valida, baixa e importa como resource pack. */
    fun importSteam(input: String, onResult: (Result<List<ModManifest>>) -> Unit) {
        if (importBusy) return
        importTitle = input
        importProgress = 0f
        scope.launch {
            var shown = -1
            fun progress(p: Float) {
                val pct = (p * 100).toInt()
                if (pct != shown) {
                    shown = pct
                    scope.launch { if (importProgress != null) importProgress = p }
                }
            }
            // Download fora do installLock (pode demorar); só o stage, que
            // usa a pasta .import compartilhada, entra na fila.
            val downloaded = withContext(Dispatchers.IO) {
                runCatching {
                    val id = dev.bunnyloader.mods.SteamWorkshop.parseId(input)
                    val item = dev.bunnyloader.mods.SteamWorkshop.fetchItem(id)
                    val zip = java.io.File(sourceContext.cacheDir, "steam/$id.zip")
                    dev.bunnyloader.mods.SteamWorkshop.download(item, zip) { p ->
                        progress(p * 0.8f)
                    }
                    // Best effort: preview vira icon.png se o pack não tiver
                    // ícone; falhar aqui não derruba a importação.
                    val preview = dev.bunnyloader.mods.SteamWorkshop
                        .downloadPreview(item.previewUrl)
                    Triple(id, zip, preview)
                }.recoverCatching { throw Exception(networkMessage(it), it) }
            }
            val staged = downloaded.mapCatching { (id, zip, preview) ->
                try {
                    installLock.withLock {
                        withContext(Dispatchers.IO) {
                            repo.stage(
                                zip,
                                onProgress = { p -> progress(0.8f + p * 0.15f) },
                                steamId = id,
                                resourcePackOnly = true,
                                steamPreview = preview,
                            ).getOrThrow()
                        }
                    }
                } finally {
                    zip.delete()
                }
            }
            handleStaged(staged, onResult)
        }
    }

    private fun handleStaged(
        staged: Result<ModRepository.StagedPackage>,
        onResult: (Result<List<ModManifest>>) -> Unit,
    ) {
        staged.fold(
            onSuccess = { pkg ->
                when {
                    pkg.choices.isNotEmpty() -> {
                        importProgress = null
                        pendingResult = onResult
                        importMinimized = false
                        pendingSubpacks = pkg
                    }
                    pkg.installed != null -> {
                        importProgress = null
                        pendingResult = onResult
                        importMinimized = false
                        pendingUpdate = pkg
                    }
                    else -> finishImport(pkg, onResult)
                }
            },
            onFailure = {
                importProgress = null
                onResult(Result.failure(it))
            },
        )
    }

    fun importPackages(uris: List<Uri>, onDone: (Int, Int, List<String>) -> Unit) {
        if (uris.isEmpty() || importBusy) {
            onDone(0, 0, if (uris.isEmpty()) emptyList() else listOf(tr("ImportBusy")))
            return
        }
        importChainActive = true
        var installed = 0
        var cancelled = 0
        val failures = mutableListOf<String>()
        fun next(index: Int) {
            if (index >= uris.size) {
                importChainActive = false
                resetImportCard()
                onDone(installed, cancelled, failures)
                return
            }
            importPackage(uris[index]) { result ->
                result.fold(
                    onSuccess = { installed += it.size },
                    onFailure = {
                        if (it is ImportCancelled) cancelled++
                        else failures += listOfNotNull(
                            displayName(sourceContext, uris[index]),
                            it.message?.takeIf(String::isNotBlank),
                        ).joinToString(": ")
                    },
                )
                next(index + 1)
            }
        }
        next(0)
    }

    fun answerUpdate(update: Boolean) {
        val pkg = pendingUpdate ?: return
        val onResult = pendingResult
        pendingUpdate = null
        pendingResult = null
        if (update) {
            importProgress = 0.95f
            finishImport(pkg, onResult ?: {})
        } else {
            scope.launch(Dispatchers.IO) { repo.discard(pkg) }
            onResult?.invoke(Result.failure(ImportCancelled()))
        }
    }

    /** selected null = cancelou; senão instala os subpacks marcados. */
    fun answerSubpacks(selected: Set<String>?) {
        val pkg = pendingSubpacks ?: return
        val onResult = pendingResult
        pendingSubpacks = null
        pendingResult = null
        if (selected == null) {
            scope.launch(Dispatchers.IO) { repo.discard(pkg) }
            onResult?.invoke(Result.failure(ImportCancelled()))
            return
        }
        importProgress = 0.95f
        scope.launch {
            val result = installLock.withLock {
                withContext(Dispatchers.IO) { repo.commitSubpacks(pkg, selected) }
            }
            importProgress = null
            onResult?.invoke(result)
            rescan()
        }
    }

    private fun finishImport(
        pkg: ModRepository.StagedPackage,
        onResult: (Result<List<ModManifest>>) -> Unit,
    ) {
        scope.launch {
            val result = installLock.withLock { withContext(Dispatchers.IO) { repo.commit(pkg) } }
            importProgress = null
            onResult(result.map { listOf(it) })
            rescan()
        }
    }

    fun exportMod(uid: String, uri: Uri): Result<Unit> = repo.export(uid, uri)

    fun uninstall(uid: String) {
        mutatePackages { catalog.uninstall(uid) }
    }

    fun uninstallMany(uids: Collection<String>, afterMs: Long = 0) {
        val targets = uids.toSet() - removing
        if (targets.isEmpty()) return
        removing = removing + targets
        scope.launch {
            delay(afterMs)
            mutatePackages { for (uid in targets) catalog.uninstall(uid) }
            removing = removing - targets
        }
    }

    fun setEnabledMany(uids: Collection<String>, on: Boolean) {
        val targets = packages.filter {
            it.uid in uids && !it.manifest.isOutdated && (it.uid in enabled) != on
        }
        if (targets.isEmpty()) return
        val order = packages.map { it.uid }
        val changed = if (on) targets.asReversed().fold(order) { acc, e -> ModOrder.activate(acc, e.uid, enabled) } else order
        for (entry in targets) repo.setEnabled(entry.uid, on)
        val targetUids = targets.map { it.uid }.toSet()
        enabled = if (on) enabled + targetUids else enabled - targetUids
        publishOrder(ModOrder.enabledFirst(changed, enabled))
    }

    fun setEnabled(uid: String, on: Boolean) {
        val entry = packages.firstOrNull { it.uid == uid } ?: return
        if (entry.manifest.isOutdated || (uid in enabled) == on) return
        val order = packages.map { it.uid }
        val changed = if (on) ModOrder.activate(order, uid, enabled) else order
        repo.setEnabled(uid, on)
        enabled = if (on) enabled + uid else enabled - uid
        publishOrder(ModOrder.enabledFirst(changed, enabled))
    }

    fun moveMod(uid: String, direction: Int) {
        publishOrder(ModOrder.move(packages.map { it.uid }, uid, direction, enabled))
    }

    fun moveModTo(uid: String, targetUid: String) {
        publishOrder(ModOrder.moveTo(packages.map { it.uid }, uid, targetUid, enabled))
    }

    private fun publishOrder(order: List<String>) {
        if (order == packages.map { it.uid }) return
        repo.saveOrder(order)
        val byUid = packages.associateBy { it.uid }
        packages = order.map { byUid.getValue(it) }
    }

    private fun mutatePackages(operation: () -> Unit) {
        scope.launch {
            try {
                installLock.withLock { withContext(Dispatchers.IO) { operation() } }
                packageError = null
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                packageError = e.message ?: tr("PackagesChangeFailed")
            }
            rescan()
        }
    }

    private val bundledUid = "2ff5d2dd-4af1-4cf4-b33c-d38f4eedd216"
    private val modpackStore = ModpackStore(context)
    var modpacks by mutableStateOf(modpackStore.list())
        private set
    var previousModpack by mutableStateOf(modpackStore.previous())
        private set

    fun saveModpack(name: String) {
        modpackStore.save(snapshotModpack(name, packages, enabled - bundledUid))
        modpacks = modpackStore.list()
    }

    var modpackBusy by mutableStateOf(false)
        private set
    var modpackStatus by mutableStateOf<String?>(null)
        private set

    private fun applyModpackNow(pack: Modpack) {
        previousModpack = snapshotModpack("", packages, enabled - bundledUid)
        modpackStore.savePrevious(previousModpack)
        val installed = packages.map { it.uid }.toSet() - bundledUid
        for (uid in enabled - bundledUid - pack.uids) setEnabled(uid, false)
        for (uid in pack.uids intersect installed) setEnabled(uid, true)
    }

    /** Instala embutidos, baixa faltantes do catálogo e aplica; falha vira aviso. */
    fun applyModpack(pack: Modpack, onDone: (List<String>) -> Unit = {}) {
        if (modpackBusy) return
        val installedByUid = packages.associateBy { it.uid }
        // Embutido instala quando falta ou é mais novo; instalado mais novo fica.
        val embedded = pack.items.filter { item ->
            val v = pack.embeddedVersions[item.uid]; val cur = installedByUid[item.uid]
            v != null && item.uid in pack.embeddedFiles &&
                (cur == null || compareVersions(v, cur.manifest.version) > 0)
        }
        val missing = remote.filter {
            it.uid in pack.uids && it.uid !in installedByUid &&
                it.uid !in pack.embeddedFiles &&
                it.remote != null && !it.manifest.isOutdated
        }
        if (missing.isEmpty() && embedded.isEmpty()) { applyModpackNow(pack); onDone(emptyList()); return }
        modpackBusy = true
        scope.launch {
            val failures = mutableListOf<String>()
            for (item in embedded) {
                modpackStatus = tr("ModpackInstalling", item.name)
                try {
                    withContext(Dispatchers.IO) { installLock.withLock {
                        repo.import(java.io.File(pack.embeddedFiles.getValue(item.uid))) {
                            require(it.uid == item.uid) { "uid divergente" }
                        }.getOrThrow()
                    } }
                } catch (e: CancellationException) { throw e }
                catch (e: Exception) { failures += item.name }
            }
            for (entry in missing) {
                val mod = entry.remote!!
                val name = entry.manifest.name
                downloads = downloads + (mod.uid to 0f)
                modpackStatus = tr("ModpackDownloading", name, 0)
                try {
                    withContext(Dispatchers.IO) {
                        downloadSlots.withPermit {
                            val file = remoteCatalog.download(mod) { p ->
                                scope.launch {
                                    if (mod.uid in downloads) {
                                        downloads = downloads + (mod.uid to p)
                                        modpackStatus = tr("ModpackDownloading", name, (p * 100).toInt())
                                    }
                                }
                            }
                            try {
                                installLock.withLock { repo.import(file) { require(it.uid == mod.uid) }.getOrThrow() }
                            } finally { file.delete() }
                        }
                    }
                } catch (e: CancellationException) {
                    downloads = downloads - mod.uid; throw e
                } catch (e: Exception) {
                    failures += name
                    downloadErrors = downloadErrors + (mod.uid to networkMessage(e))
                }
                downloads = downloads - mod.uid
            }
            modpackStatus = null
            scanPackages()
            applyModpackNow(pack)
            modpackBusy = false
            onDone(failures)
        }
    }

    /** Exporta o .blpack com os pacotes instalados embutidos no arquivo. */
    fun exportModpack(pack: Modpack, uri: Uri): Result<Unit> = runCatching {
        val byUid = packages.associateBy { it.uid }
        val items = pack.items.filterNot { it.uid == bundledUid }.map { byUid[it.uid]?.let { e -> it.copy(version = e.manifest.version) } ?: it }
        val embedded = items.filter { it.uid in byUid }
            .associate { it.uid to { o: java.io.OutputStream -> repo.writePackageZip(it.uid, o) } }
        val out = sourceContext.contentResolver.openOutputStream(uri, "wt")
            ?: error("no output stream")
        out.use { writeBlpack(pack.copy(items = items), embedded, it) }
    }

    /** Importa .blpack (contêiner ou manifesto antigo); valida e abre a prévia. */
    fun importModpack(uri: Uri): Result<Modpack> = runCatching {
        val input = sourceContext.contentResolver.openInputStream(uri)
            ?: throw BlpackException("ModpackInvalid")
        val temp = java.io.File(sourceContext.cacheDir, "modpack-import.blpack")
        var total = 0L
        input.use { stream ->
            temp.outputStream().use { out ->
                val buffer = ByteArray(64 * 1024)
                while (true) {
                    val n = stream.read(buffer); if (n < 0) break
                    total += n
                    if (total > BLPACK_CONTAINER_MAX_BYTES) throw BlpackException("ModpackTooLarge")
                    out.write(buffer, 0, n)
                }
            }
        }
        val magic = temp.inputStream().use { byteArrayOf(it.read().toByte(), it.read().toByte()) }
        val pack = if (magic.contentEquals(byteArrayOf(0x50, 0x4B))) {
            val dest = java.io.File(sourceContext.cacheDir, "modpack-embedded/${System.currentTimeMillis()}")
            parseBlpackContainer(temp, dest)
        } else {
            if (total > BLPACK_MAX_BYTES) throw BlpackException("ModpackTooLarge")
            parseBlpack(temp.readText(Charsets.UTF_8))
        }
        modpackStore.save(pack)
        modpacks = modpackStore.list()
        pack
    }

    /** Exclui modpacks salvos; devolve quantos saíram, ou -1 se não gravou. */
    fun deleteModpacks(names: Set<String>): Int {
        val removed = modpackStore.delete(names)
        if (removed > 0) {
            modpacks = modpackStore.list()
            previousModpack = modpackStore.previous()
        }
        return removed
    }

    fun undoModpack() {
        val previous = previousModpack ?: return
        previousModpack = null
        modpackStore.savePrevious(null)
        val installed = packages.map { it.uid }.toSet() - bundledUid
        for (uid in enabled - bundledUid - previous.uids) setEnabled(uid, false)
        for (uid in previous.uids intersect installed) setEnabled(uid, true)
    }


    private suspend fun scanPackages() {
        val scanned = installLock.withLock {
            withContext(Dispatchers.IO) {
                repo.list().mapNotNull { m -> repo.dirOf(m.uid)?.let { catalog.fromDisk(m, it) } }
            }
        }
        // Uma ativação pode ocorrer durante a leitura: aplica a preferência atual.
        enabled = scanned.filter { !it.manifest.isOutdated && repo.isEnabled(it.uid) }
            .map { it.uid }.toSet()
        val byUid = scanned.associateBy { it.uid }
        packages = ModOrder.resolve(scanned.map { it.uid }, repo.savedOrder(), enabled)
            .map { byUid.getValue(it) }
        installed = byUid.keys
        installedVersions = scanned.associate { it.uid to it.manifest.version }
        val catalogIds = entries.map { it.uid }.toSet()
        imported = packages.filter { it.uid !in catalogIds }
        // Atualizado continua na janela aberta (marcado como feito); só
        // sai o que foi desinstalado.
        updateNotices = updateNotices.filter { it.uid in installedVersions }
    }

    /**
     * Relê o disco. Chamado quando o launcher volta à frente: quem editou ou
     * colou um pacote em bunny_packs pelo gerenciador de arquivos vê na hora.
     */
    fun rescan() {
        refreshRequested = true
        if (refreshRunning) return
        refreshRunning = true
        scope.launch {
            refreshingPackages = true
            try {
                while (refreshRequested) {
                    refreshRequested = false
                    scanPackages()
                    if (remoteStatus == RemoteStatus.Ready || remoteStatus is RemoteStatus.Failed) {
                        offerUpdateNotices(remote)
                    }
                }
                dev.bunnyloader.game.AotImages.requestSync(sourceContext)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                packageError = e.message ?: tr("PackagesReadFailed")
            } finally {
                refreshingPackages = false
                refreshRunning = false
            }
        }
    }
}

/** O usuário respondeu "não" ao "atualizar?": não é erro. */
class ImportCancelled : Exception("import cancelled")

sealed interface RemoteStatus {
    data object Idle : RemoteStatus
    data object Loading : RemoteStatus
    data object Ready : RemoteStatus
    data class Failed(val message: String) : RemoteStatus
}

private const val SHOWN_AT = "@shownAt"

/** Voltar à aba Explorar dentro disto não baixa a lista de novo. */
private const val REMOTE_TTL_MS = 10 * 60 * 1000L
