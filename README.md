# Discovering Secrets 2.0.6 - Digital Artifacts (experimental)

Based on 2.0.5 Document Recovery with the existing Cache Reset Fix. See [LEIA_2.0.6.txt](LEIA_2.0.6.txt). Build with SETUP_AND_BUILD.BAT; open portable-2.0.6/DiscoveringSecrets.exe. Earlier instructions are historical.

# Discovering Secrets 2.0.5 - Document Recovery (experimental)

Based on the supplied 2.0.4 FULL GPL package, including its Cache Reset Fix.
See [LEIA_2.0.5.txt](LEIA_2.0.5.txt) for build, scope and validation.
Build with SETUP_AND_BUILD.BAT; open portable-2.0.5/DiscoveringSecrets.exe.
Earlier instructions below are historical and must not be used to install this version.

# Discovering Secrets 2.0.3 — thumbnail source isolation (experimental)

See [LEIA_2.0.3.txt](LEIA_2.0.3.txt) for thumbnail source checks and audit instructions. See [LEIA_2.0.2.txt](LEIA_2.0.2.txt) for this folder-scope update and [LEIA_2.0.0.txt](LEIA_2.0.0.txt) for architecture, output layout and limitations. The historical notes below document earlier versions and do not supersede the 2.0.2 instructions.

# Discovering Secrets 1.0.14 — código-fonte experimental

## 1.0.14 — Experimental lightweight Deep Scan

- On physical disks and RAW images, Deep Scan + Recovery only (no AI) + Retain originals OFF publishes image/video candidates from metadata or carved signatures without eager full-file hashing or copying. Candidates are explicitly marked unverified.
- Known media candidates use the existing lazy preview workers. Preview and playback can read bounded raw-signature regions as well as filesystem locators. Independent read handles are attempted; shared-handle fallback remains.
- No initial duplicate metadata count in this path; the metadata phase can have limited percentage resolution. Retained-original export, AI and archive modes retain the previous processing path. Other candidate formats may still require full processing.
- Retain originals defaults OFF; enable it explicitly for verified evidence export. The lightweight path does not implement deferred original export or direct MFT parsing.
- Windows compilation, UI, TSK, FFmpeg playback and real disk performance are unverified. Keep 1.0.13 for comparison. Build with SETUP_AND_BUILD.BAT; launch portable-1.0.14/DiscoveringSecrets.exe.

## 1.0.13 — Raw signature throughput
- 16 MiB scan windows and SSE2 signature prefilter on x64; original structural validators remain in place. The signature parser is still serial, but I/O can overlap it.
- Independent read-only overlapped handle; adaptive read-ahead of 64–512 MiB (4–32 slots) for sufficiently large raw ranges. Falls back to the original reader if unavailable. No added dependencies.
- Approximate 256-cell regional coverage map, raw cursor, elapsed time and estimated remaining time. A colored cell indicates an intersecting region, not proof every byte in that cell was read. The CSV remains the detailed coverage record.
- TSK still detects the filesystem per partition (Quick may repeat detection during the inventory); no per-sector multi-filesystem detection was added. Deep scans preserve their previous allocation/metadata policy. AI and candidate validation can still stall the scan.
- Linux synthetic cached RAW benchmark: 256 MiB, identical 64 candidates; median of 3 runs 0.871 s (1.0.12) vs 0.112 s (1.0.13). Not a Windows or NVMe benchmark. See TEST_RESULTS.txt.

## 1.0.13 — Three scan modes and explicit coverage
- Quick: allocated files only, metadata-first selective header checks (including common opaque cache names), no raw carving or archive expansion. Optional AI and lazy image/video previews; Quick on folders uses the existing file scanner. No retained original cache for Quick disk results.
- Deep Scan: existing and deleted metadata entries selected by media extension, then raw signatures in unallocated ranges, unrecognized partitions and gaps/tail outside filesystem regions. Deep Scan + Archives adds archive inspection and broader header checks. Folder sources cannot access deleted files or raw sectors. MTP/PTP has an independent dropdown and exposes only shared objects.
- Progress: determinate throughout the scan; initial metadata count prepares the denominator (percentage does not advance during that count); Deep modes use a weighted estimate of directory enumeration, candidate processing and block coverage. The bar is capped below 100% until successful completion and report verification. Media processing may pause percentage movement. This is coverage of the selected mode, not a count of all bytes read.
- CSV records partition offsets and lengths, raw ranges scanned or intentionally omitted, and incomplete coverage. Unrecognized filesystem regions in Deep modes are scanned as raw data, not silently ignored. A raw scan does not recover all fragmented or overwritten files; TRIM and unsupported formats remain limitations.
- Compile with SETUP_AND_BUILD.BAT; launch portable-1.0.13/DiscoveringSecrets.exe. Portable unit tests do not validate the Windows UI, TSK, AI or FFmpeg integration.

## 1.0.11 — Progresso por entradas de metadados
- Nos três modos rápidos, uma contagem inicial percorre as entradas de diretório sem analisar conteúdo. A barra permanece estática com o contador visível nessa fase. Na varredura seguinte, a porcentagem representa entradas examinadas / entradas contadas, não bytes do disco.
- Se a contagem falhar, não há porcentagem fictícia. Mudanças no inventário são registradas; 100% só aparece após conclusão bem-sucedida. A cobertura de regiões permanece separada.
- A contagem inicial acrescenta uma passagem de metadados. Deep Scan e demais modos avançados não foram modificados.
- Execute SETUP_AND_BUILD.BAT e abra portable-1.0.11/DiscoveringSecrets.exe.

## 1.0.10 — Cobertura e AI Flagged

- Os três modos rápidos respeitam Full AI, Fast AI e Recovery only. A escolha de IA não é mais substituída silenciosamente. Com IA, candidatos a imagens e PDFs de até 64 MiB são decodificados e vídeos são amostrados pelo FFmpeg; os escores válidos alimentam AI flagged e Below threshold. Falhas de decodificação e limites permanecem sem escore. O CSV mantém o diagnóstico de cabeçalho/estrutura acrescido do resultado de IA. Sem SHA-256 individual nem retenção dos originais nesses modos.
- Recovery only mantém o caminho rápido de descoberta com miniaturas sob demanda. A classificação de IA opcional ocorre no callback da varredura, de forma síncrona, portanto pode aumentar muito a duração, especialmente em Full AI com vídeos. O limite de tamanho e os limites de amostragem dos decodificadores continuam aplicáveis. Search Alterations classifica apenas os candidatos que esse modo lista.
- A barra fica indeterminada durante a enumeração de metadados. O resumo mostra sistemas de arquivos percorridos, não suportados, incompletos, regiões brutas não examinadas e entradas visitadas. O relatório registra offsets e comprimentos. Uma varredura completa de metadados não significa leitura integral do dispositivo.
- Preservadas as filas de prévias de vídeo/imagens e a reprodução FFmpeg da 1.0.9. Sem novas dependências. Execute SETUP_AND_BUILD.BAT e abra portable-1.0.10/DiscoveringSecrets.exe.
- Testes portáveis não incluem compilação MSVC, ONNX, TSK, FFmpeg nem GUI. Valide em Windows, com fonte autorizada e destino físico separado.

## 1.0.8 — Reprodução direta de vídeo

- Duplo clique ou Play video abre o player local FFmpeg/SDL, mesmo antes da miniatura.
- Nos três modos rápidos, o player usa o localizador do sistema de arquivos, valida inode, sequência, tamanho e alocação e lê por demanda, sem copiar nem calcular hash do vídeo inteiro. Não é uma verificação de integridade; arquivos apagados ou alterados podem não reproduzir.
- Nos modos avançados, o caminho de reprodução do conteúdo retido e verificado é preservado. Vídeos sem localizador nem conteúdo retido não podem ser reproduzidos.
- A miniatura permanece sob demanda; a busca e as filas de imagens não foram modificadas. A fonte permanece somente leitura. Space pausa, setas esquerda/direita buscam 5 s, cima/baixo volume, F tela cheia, M mudo, Esc fecha.
- Execute SETUP_AND_BUILD.BAT e abra portable-1.0.8/DiscoveringSecrets.exe. O player depende de FFmpeg/SDL já existentes. A execução do player Windows e sua interação com TSK ainda exigem teste real.

## 1.0.6 — desempenho das miniaturas e vídeo sob demanda

- Três tarefas de imagens visíveis simultâneas e uma independente para vídeo selecionado, em vez de um único worker. Não se decodifica todo o catálogo. A conclusão notifica a UI; o timer também verifica a conclusão.
- Contextos TSK e leitores são reutilizados por lane e partição; nenhum handle TSK é usado simultaneamente por dois workers. As leituras com ponteiro compartilhado continuam serializadas para segurança. Origem aberta somente para leitura.
- Cache de prévias em RAM de até 256 MiB (1024 entradas; alocação sob demanda), com fallback no arquivo temporário existente. Cache de metadados físicos de 32 MiB por leitor mais 1 MiB de scratch (antes 8+1 MiB). Memória efetivamente utilizada depende da atividade; não há reserva de RAM inútil.
- Vídeo sob demanda em lane própria, sem esperar as imagens. Duplo clique permite nova tentativa após falha. Reconhecimento FLV/ASF/MPEG-TS adicional. Primeiro quadro decodificável quando a posição solicitada é zero. Limite lógico de 128 MiB por tentativa de vídeo; timeout FFmpeg de 8 s permanece. Imagens até 64 MiB, codecs e limites de dimensões existentes. Conteúdo sobrescrito, TRIM, formato sem suporte ou erro de leitura podem impedir a prévia. Não é teste de integridade nem prova forense.
- Modos e menu preservados. Sem IA/hash de originais nos três modos rápidos. Show sensitive previews permanece necessário para a exibição autorizada. Nenhuma nova dependência.
- Execute `SETUP_AND_BUILD.BAT`, abra `portable-1.0.6/DiscoveringSecrets.exe`. Testes portáveis em Linux: 14/14; compilação MSVC, integração TSK/WIC/FFmpeg, GUI e desempenho real no Windows ainda não validados. O teste adicional de cache no Windows está incluído, mas não foi executado aqui.

## 1.0.4 — correção das prévias nos modos rápidos

A opção Quick scan previews agora é respeitada nos três modos rápidos, inclusive Extension Scan. Com ela desmarcada, Extension Scan não lê conteúdo. Com ela marcada, candidatos a imagens estáticas de até 8 MiB podem ser lidos para gerar miniaturas sem IA nem hash dos arquivos. O limite acumulado de 256 MiB foi eliminado; o limite por imagem e o limite do decodificador permanecem. A leitura e decodificação são síncronas na thread de varredura e podem reduzir a velocidade. O cache temporário cresce com o número de miniaturas no destino separado. Arquivos maiores, vídeos, PDFs, imagens ilegíveis ou sem codec compatível não recebem prévia nesses modos. O menu e os modos avançados da 1.0.3 foram preservados. Execute `SETUP_AND_BUILD.BAT` e abra `portable-1.0.6/DiscoveringSecrets.exe`. Os itens abaixo descrevem versões históricas.

## 1.0.3 — organização do menu

Os modos aparecem em ordem aproximada de custo, com Extension Scan, Fast Metadata e Search Alterations no topo. Os IDs internos são preservados e a seleção da fonte usa a compatibilidade do modo. Nenhuma alteração no motor de varredura. Execute `SETUP_AND_BUILD.BAT` e abra `portable-1.0.3/DiscoveringSecrets.exe`.

## 1.0.2 — três buscas independentes em disco físico e imagem RAW

- **Extension Scan:** enumera arquivos existentes e candidatos deletados pelo nome/extensão e registros do sistema de arquivos; não lê conteúdo deliberadamente. Mostra resultados durante a enumeração, sem miniaturas reais.
- **Fast Metadata (padrão ao selecionar um disco):** verifica até 512 bytes de cada candidato por extensão conhecida, sem extensão ou com extensões comuns de cache. Não calcula hashes dos arquivos, não analisa IA, não descompacta arquivos e não varre espaço não alocado. Extensões arbitrariamente adulteradas podem escapar.
- **Search Alterations:** examina cabeçalhos de todos os arquivos enumeráveis e verifica estruturas de formatos suportados; lista discrepâncias e suspeitas, não prova adulteração nem garante integridade. O custo depende do número de arquivos e leituras aleatórias. Formatos sem assinaturas confiáveis têm limitações. Não busca espaço não alocado.
- **Quick scan previews:** opcional nos dois modos que leem conteúdo; imagens de até 1 MiB, com limite acumulado de 256 MiB de dados de imagem lidos para miniaturas por sessão. Não há prévias de vídeos/PDFs nesses modos. As miniaturas podem ser interrompidas pelo limite. Os resultados chegam durante a busca; a barra é animada quando o total é desconhecido.
- Os modos Deep Scan e Disk Signatures permanecem explicitamente avançados, com os custos e funcionalidades anteriores. Os três modos rápidos catalogam resultados em CSV; não retêm originais para exportação. O SHA-256 final protege o relatório, não os arquivos de origem. A origem continua somente leitura.

Execute `SETUP_AND_BUILD.BAT` e abra `portable-1.0.2/DiscoveringSecrets.exe`. A versão não foi compilada ou testada no Windows neste ambiente.

## 1.0.0 — Discovery, Metadata Recovery e Search Corruption

Preserve `.deps` e `models`, execute `SETUP_AND_BUILD.BAT` e abra `portable-1.0.0/DiscoveringSecrets.exe`.

- Extension Scan (catalog only): catálogo por extensão e metadados TSK, sem leitura deliberada do conteúdo, hash, IA ou exportação de originais.
- Search Corruption (disk metadata): triagem estrutural rápida de JPEG, PNG, GIF, BMP, WEBP, AVI, PDF, MP4/MOV e ZIP e alguns derivados. Não verifica CRC do conteúdo, não decodifica nem repara arquivos. Suspeita não prova corrupção; plausibilidade não prova integridade.
- Metadata Recovery (extensions): recuperação com filtragem de extensões de arquivos alocados, preservando inspeção de deletados, sem carving de espaço não alocado.
- Deep Scan: catálogo de candidatos por partição antes da análise de conteúdo, ordenado por inode; os handles TSK são reabertos na mesma thread com verificação de tamanho, sequência e estado. Carving de espaço não alocado continua nos modos anteriores. A enumeração e análise são fases separadas, não simultâneas; a pipeline de imagens existente continua disponível na recuperação normal.
- Os novos modos usam RAW/disco físico com sistema de arquivos suportado pelo TSK. Não cobrem partições sem metadados acessíveis, UDF de fallback ou dispositivos MTP. O catálogo fica em RAM e pode exigir memória relevante em discos com milhões de entradas.
- Os modos de diagnóstico geram CSV e SHA-256 do relatório, não SHA-256 do conteúdo nem prévias. Para recuperar conteúdo, faça uma nova varredura de recuperação. Não há reutilização persistente do catálogo entre scans.
- 13/13 testes portáveis aprovados em Linux; GUI, integração Windows/TSK, NVMe e compilação MSVC não testadas aqui. Não há garantia de ganho de velocidade real.

## Histórico (0.9.9 e anteriores)

## 0.9.9 — Metadata performance
- Full cumulative package. Preserve `.deps` and `models`; run `SETUP_AND_BUILD.BAT`; open `portable-0.9.9/DiscoveringSecrets.exe`. No new dependencies.
- Metadata status separates scan throughput (wall-clock interval), cumulative average Windows ReadFile throughput (time spent in calls), entries per second, headers, listed and filtered counts, and current work (walk/header/media/video/hash). ReadFile average is not a hardware benchmark.
- Optional `Fast metadata (extensions only for allocated files)` is off by default and requires confirmation. Skips header probes for allocated files with unlisted extensions; retains probes for deleted files, extensionless files, recognized media extensions, common opaque/cache extensions and supported archive extensions in Ultra Deep. Renamed media may be missed; CSV records limited metadata coverage and skipped count. Unallocated carving is unchanged.
- Throttles nonblocking image pipeline polling during Deep Scan to once per 20 ms; final draining remains unchanged. No change to source or evidence integrity rules.
- Full Windows build and real throughput not validated.

## 0.9.8 — historical notes

## Deep Scan / physical I/O
- Full cumulative package. Preserve `.deps` and `models`; run `SETUP_AND_BUILD.BAT`; open `portable-0.9.8/DiscoveringSecrets.exe`.
- Metadata cache 8 MiB (128 x 64 KiB); known unreadable sectors are not reread when Skip bad sectors is enabled. No zero substitution.
- If a speculative cache read encounters a bad sector outside the request, retry only the aligned requested bytes, not the entire window.
- UI shows returned source bytes, read calls, MiB/s, and offset/time of a pending ReadFile after 2 s. During metadata traversal the total is unknown; the label says Metadata. The rate includes processing time and does not measure hardware maximum. Synchronous driver I/O can still block.
- Deep Scan shows estimated progress to 0.001% when the phase has a measurable denominator; metadata discovery remains explicitly indeterminate. UI progress posts are throttled.
- No reduction of file/header coverage or source-hash checks; no additional dependencies. Windows build and actual device throughput not verified.



## Versão 0.9.7 — instruções atuais

- Pacote FULL cumulativo, baseado no PerformanceSignatureFix 0.9.6. Preserve `.deps` e `models`, execute `SETUP_AND_BUILD.BAT` e abra `portable-0.9.7/DiscoveringSecrets.exe`. Não há novas dependências em relação ao pacote-base.
- Exportação de arquivos soltos e ISO: assinaturas RAW/não alocadas geram `Media/Recovered_by_signature/Images`, `Videos`, `Documents`, `Archives` ou `Other`, sem pasta por offset. Nome `offset_<bytes>_length_<bytes>.<ext>`; ambos os números são decimais de 64 bits. O manifesto continua registrando a origem integral, o tamanho e os hashes. Estruturas originais de arquivos com metadados e de arquivos dentro de compactados permanecem. A verificação de bytes e a política de não sobrescrever arquivos permanecem.
- O manifesto cresce geometricamente, reduzindo realocações durante exportações grandes. Todas as otimizações do pacote-base foram mantidas, inclusive o progresso de assinaturas em 0,001%, as melhorias de preview e o cache posicionado. Nenhuma nova medição em disco físico foi realizada.
- Os testes do núcleo e a releitura de uma ISO sintética com os novos caminhos foram executados em Linux. Compilação completa e operações Win32 continuam sem validação. O kit offline integral ainda não está incluído.

## Versão 0.9.6 — histórico

Extraia o FULL sobre os fontes existentes, preserve `.deps` e `models`, execute `SETUP_AND_BUILD.BAT` e abra `portable-0.9.6/DiscoveringSecrets.exe`. O BAT instala SDL2 para reprodução de vídeo/áudio e tenta preparar o DirectML opcional (CPU continua disponível). Não execute a versão antiga.

- Performance: `Multicore processing`, `CPU threads`, `Prioritize thumbnails`, `GPU acceleration (DirectML)` e `Hardware video decoding`. O DirectML e D3D11VA ficam desmarcados por padrão. Pipeline de imagens: uma fila de até 8 tarefas / 128 MiB, hash, miniatura e inferência em workers distintos, leitura física serial. A fila não paraleliza PDFs/vídeos nem leitura física. A inferência pode usar os threads configurados; não é um limite global de threads do processo.
- `Skip bad sectors` (desmarcado inicialmente) e `Read retries` (0–3, padrão 1): para discos físicos, divide leituras com erros de mídia até o setor lógico, registra offsets únicos, tamanho e erro Win32 no CSV, prossegue no carving quando o erro é localizado. Não insere zeros nas evidências. Uma varredura com falhas não é declarada integral. Erros de desconexão/permissão e bloqueios no driver não são resolvidos por essa opção. Aquisição RAW integral continua estrita; não gera imagem falsamente idêntica com setores ausentes.
- Arquivos grandes identificados por metadados são lidos em blocos, com hash e retenção; imagens/PDFs acima de 64 MiB ainda podem ficar sem miniatura/IA. Carving ampliado a MP4/MOV, HEIF, JP2/JXL contêiner e MKV/WEBM de tamanho explícito, além de BMP/AVI/WEBP grandes com comprimento declarado. Os demais candidatos delimitados por marcadores continuam com limite de 64 MiB. Carving contíguo experimental, sem garantia de reconstrução de fragmentos, nomes ou diretórios; não equivale a hash histórico pré-exclusão. Registros órfãos não recebem um percurso dedicado adicional.
- `Open preview...` / duplo clique, `Play with audio...`: player separado (FFmpeg + SDL2) acessa exclusivamente os bytes retidos e verificados no cache, sem copiar o vídeo inteiro para outro arquivo. Space/P = pausa, S = quadro seguinte, Left/Right = +/-5 s, Home = início, Up/Down = volume, M = mudo, F = tela cheia, Esc/Q = fechar. Sincronia A/V experimental; sem controle de velocidade. Decodificação D3D11VA opcional com fallback inicial; codecs/drivers podem falhar, prévia de quadro tenta CPU novamente. Nenhum ganho de velocidade garantido.
- Testes portáveis de núcleo, incluindo falhas simuladas de leitura, não validam Win32, áudio, GPU ou operações físicas. Teste exclusivamente em mídia de laboratório e não use como ferramenta pericial validada.

## Versão 0.9.5 — histórico

- Extraia este pacote FULL sobre os fontes anteriores. Preserve `.deps` e `models`, execute `SETUP_AND_BUILD.BAT` e abra `portable-0.9.5/DiscoveringSecrets.exe`. Sem novas dependências em relação à 0.9.4.
- Deep/Ultra Deep: se TSK não abre o sistema de arquivos, a partição ou o disco sem tabela são examinados por assinaturas, inclusive se o reconhecimento extra resultar UNKNOWN. Regiões não alocadas reportadas pela tabela também são examinadas; estruturas de metadados da tabela são excluídas. O modo explícito de assinatura continua disponível para examinar todo o dispositivo.
- Limitações de metadados são registradas no CSV, sem miniaturas falsas nem contagem como falha de leitura. Erros reais de leitura e cancelamentos ainda são tratados como incompletos. A leitura física continua apenas em modo leitura. UDF pode produzir duplicatas ao fazer as duas buscas.
- Carving de PDF contíguo com validação de startxref e EOF. Pode recuperar apenas a primeira revisão válida de PDFs com atualizações incrementais; não garante tamanho original. Limite de 64 MiB para candidatos de carving; fragmentação e formatos sem parser de extensão continuam limitantes. AVI já suportado; MP4/MOV/MKV/WEBM por metadados, não por carving nesta versão.
- Testes portáveis C17 passaram (11/11), incluindo PDF/AVI em RAW sintético. Compilação Win32/TSK e comportamento em disco físico ainda não validados. Hashes são dos bytes efetivamente recuperados, não prova de identidade com um arquivo excluído anterior.

## Versão 0.9.4 — histórico (usar o caminho 0.9.5 acima)

- Execute `SETUP_AND_BUILD.BAT` preservando `.deps` e `models`. Abra `portable-0.9.4/DiscoveringSecrets.exe`. O vcpkg acrescenta libudfread 1.2.0; o motor The Sleuth Kit 4.12.1 não muda.
- Em Deep/Ultra Deep, se TSK não abre uma partição (ou imagem sem tabela), o novo módulo verifica assinaturas de UDF, ReFS, XFS, F2FS, Btrfs e ZFS. Assinaturas indicam candidatos, não comprovam integridade. O leitor adicional não é chamado para sistemas já interpretados por TSK. Imagens híbridas ISO/UDF reconhecidas pelo TSK continuam usando ISO9660.
- UDF com blocos de 2048 bytes: libudfread lê os arquivos existentes por callbacks sobre o leitor de origem, sem montar o dispositivo, preservando caminhos conhecidos; gera resultados pelo fluxo de mídia existente. Não implementa metadados de arquivos apagados nem mapa de alocação. Se falhar a leitura UDF, tenta carving limitado à partição. A enumeração atual de discos físicos não lista unidades ópticas separadamente; use imagem de disco UDF.
- ReFS, XFS, F2FS, Btrfs e ZFS: identificação heurística e recuperação pelas assinaturas já implementadas, somente dentro dos limites da partição. Não interpretam árvores de diretórios, fragmentação, compressão ou criptografia do sistema. ZFS procura apenas anéis dos dois labels iniciais. A operação registra cobertura incompleta e distingue resultados por assinatura de arquivos excluídos conhecidos; não marca a varredura como integralmente concluída. ReFS montado e acessível pelo Windows continua disponível pelo Simple Scan. Não instala drivers.
- Preservadas as mudanças de imagens, HEX, exportação e preparação do destino de 0.9.3. Nenhum módulo destrutivo foi alterado. O desempenho do fallback por assinaturas depende do tamanho da partição; pode ser mais demorado que a leitura por metadados.
- 11 testes do núcleo passaram em Linux, incluindo reconhecimento sintético. Não foi executada compilação Windows nem teste de leitura UDF real, recuperação dos novos sistemas em disco físico ou benchmark. Não utilizar como ferramenta validada sem testes independentes.

## Versão 0.9.3 — histórico (usar o caminho 0.9.4 acima)

- Execute `SETUP_AND_BUILD.BAT` mantendo `.deps` e `models`. Abra `portable-0.9.3/DiscoveringSecrets.exe`. A pasta de compilação é `build-discovering-secrets-0.9.3`.
- Disk Manager: lista discos físicos 0–63 acessíveis, mesmo sem letra, com tamanho, modelo, serial e estilo de partição quando disponíveis. Reabre a lista a cada clique. Discos RAW de origem são encaminhados à busca por assinaturas, sem inicialização.
- Preparação de destino USB: requer origem física distinta com serial verificável, ausência de resultados e execução elevada; permite discos com ou sem partições. A preparação é destrutiva, inclusive remoção de partições existentes após confirmação. Utiliza Windows Storage e uma confirmação explícita por número/serial. QUICK cria partição e formata; FULL faz formatação completa do volume; ZERO tenta sobrescrever e reler todos os setores logicamente acessíveis antes de criar a partição. GPT/MBR e NTFS/exFAT. Selecionar a nova letra depois. A política local de PowerShell pode impedir a operação; não é alterada. ZERO não é sanitização de firmware e não garante eliminação de áreas remapeadas, especialmente em SSDs. Não utilizar em evidências. O módulo não foi testado em Windows; testar exclusivamente em mídia descartável.
- Imagens: além de JPEG, PNG, BMP, GIF, TIFF, WebP e AVIF, reconhece candidatos HEIC/HEIF, TGA, PSD, JP2/J2K, ICO, DNG, CR2, CR3, NEF, ARW, RAF, JXL, JXR e PCX. Alguns subtipos TIFF RAW exigem metadados no cabeçalho disponível e podem ser classificados como TIFF. TGA é heurístico. A prévia usa WIC ou fallback FFmpeg quando um decodificador compatível estiver disponível; reconhecer o formato não garante decodificação nem classificação IA. Carving acrescenta GIF e ICO; outros formatos novos dependem de metadados disponíveis. Não inclui novos codecs ou bibliotecas externas.
- Prévia provisória de vídeo antes da leitura integral e da conferência SHA-256; resultado sem confirmação não é exportável. Os filtros podem ocultar resultados ainda não classificados. O restante da varredura continua sequencial; ainda pode haver espera por leitura física ou por um vídeo grande.
- HEX: janela somente leitura, páginas de 4096 bytes, offsets de 64 bits, ASCII, cópia de página, tamanho e SHA-256, para mídia com bytes originais retidos e verificados.
- Windows, PowerShell Storage, dispositivos físicos e desempenho ainda não testados. Use somente discos descartáveis de teste antes de considerar uso pericial. As instruções de versões anteriores abaixo são históricas.

**Developed by Bruno Maia Giordano** — GPL-3.0-or-later. Anteriormente SlamThatPorn.

Esta seção substitui as descrições históricas que se seguem.

### Desempenho e janela avulsa (0.9.1)

- Full AI (padrão): preserva o intervalo de três segundos e os limites anteriores. ONNX Runtime e FFmpeg passam a selecionar threads automaticamente; não há garantia de aceleração para todos os processadores.
- Fast AI: imagens e PDFs continuam com o método anterior; vídeos são analisados apenas em quadros-chave (sujeito ao suporte do decodificador). As pontuações de vídeos são parciais e podem omitir conteúdo entre quadros-chave. O modo é registrado no CSV.
- Recovery only: não inicializa a sessão ONNX nem calcula pontuações. Gera uma prévia do primeiro quadro/página disponível, mantendo itens sem pontuação no filtro de não classificados; hashes e retenção de originais continuam. Se a prévia falhar, registra erro. Não equivale à classificação em segundo plano.
- Vídeo retido: a primeira leitura calcula SHA-256 e alimenta o cache de originais simultaneamente; a decodificação lê o cache. Uma segunda leitura da origem verifica alteração; a exportação continua conferindo o hash do cache e do destino. Não houve alteração no código de exportação.
- Atualizações da contagem da grade agrupadas aproximadamente a cada 120 ms e no término. Entrega de resultados ainda síncrona e arquivos ainda processados em sequência. Não há DirectML, IA em segundo plano nem benchmark de desempenho nesta revisão.
- Habilite Show sensitive previews e use duplo clique ou Open preview... para abrir janela avulsa de imagem/PDF/vídeo. PDF permite navegação de páginas quando aberto após a varredura (reabra depois de finalizar); vídeo permite navegação de quadros sem áudio, exige original retido. A decodificação ao procurar outro quadro ainda é síncrona. As janelas fecham quando as prévias são ocultadas ou uma nova varredura inicia. O ícone do EXE foi derivado do pictograma da marca original; o cabeçalho permanece intacto. O ICO também é copiado para o portable.


- Execute `SETUP_AND_BUILD.BAT` preservando `.deps`, `models` e as dependências. Abra `portable-0.9.1/DiscoveringSecrets.exe`, não o executável antigo. A compilação usa `build-discovering-secrets-0.9.1` para não reaproveitar objetos de versões antigas. Não há novas dependências em relação à versão 0.8.1. A logo original está embutida e a versão 0.9.1 aparece no título, cabeçalho, About e metadados do EXE; o setup verifica a identidade do binário. As seções abaixo são histórico, não instruções atuais.
- A grade e a lista usam seleção múltipla nativa do Windows: Ctrl+clique, Shift, Ctrl+A e Select all. A seleção refere-se ao filtro atual; mudar o filtro limpa a seleção. A exportação tem opções de selecionados, todos retidos, RAW físico integral e ISO com RAW integral.
- Retain originals deve estar habilitado antes do scan. A exportação é para o destino validado da sessão. Caminhos conhecidos são preservados sob Media/; partições e candidatos excluídos têm diretórios próprios. Conteúdo de arquivos compactados recebe .contents; recuperação por assinatura tem pasta própria e não recupera nomes originais desconhecidos. Caracteres incompatíveis com Windows são codificados, e colisões de nomes não são sobrescritas: a operação falha sem marcador de verificação. Nomes ISO incompatíveis também podem impedir a exportação verificada. Os caminhos originais completos são registrados no MANIFEST.CSV.
- SHA-256 da leitura original é comparado com o cache retido e os arquivos gravados. ISO de mídias é relida e comparada byte a byte ao cache previamente verificado. MANIFEST.CSV com ambos os hashes somente é gravado como registro externo após a verificação; VERIFIED.txt indica conclusão. A ISO também possui SHA-256 próprio. Aquisição RAW verifica o hash da leitura física anterior à cópia contra o RAW gravado. ISO integral contém DISK.RAW, e é relida para comparar os bytes ao RAW verificado. O RAW intermediário permanece no destino. A opção ISO integral exige pelo menos três vezes a capacidade do disco disponível; espaço adicional pode ser necessário. Erros ou cancelamento deixam arquivos potencialmente incompletos, sem marcador final válido. Não há substituição de setores ilegíveis por zeros. O hash de um arquivo recuperado não prova identidade com seu conteúdo antes da exclusão.
- Video preview: habilite Show sensitive previews e selecione um vídeo retido; abra a janela pelo botão ou duplo clique. Permite escolher posição temporal, avançar/retroceder cinco segundos e ir ao quadro de maior pontuação. Não há reprodução contínua nem áudio. Busca de quadros depende do suporte do decodificador e pode falhar em arquivos truncados. Para dados de origem vivos, o hash é da leitura realizada, não uma garantia de imutabilidade do dispositivo; utilize bloqueador físico de escrita.
- Testes desta revisão em Linux: oito testes C17. A revisão 0.9.0 também teve round-trip ISO hierárquica com dados sintéticos. Não houve compilação MSVC nem validação das janelas Win32, dos discos físicos ou da aquisição ISO de disco grande. Não é ferramenta forense certificada. Valide com mídias sintéticas antes de qualquer uso operacional.

---

# SlamThatPorn 0.8.1 — atualização experimental

**Developed by Bruno Maia Giordano** — GPL-3.0-or-later.

Esta seção prevalece sobre as descrições históricas das versões anteriores abaixo.

- Novos módulos de análise de quadros de vídeo via FFmpeg, identificação visual de vídeo, filtros de mídia e IA, indicação de progresso quando há total conhecido, identificação de letras de unidades e consulta HEX dos bytes disponíveis.
- Exportação de arquivos originais e contêiner ISO, aquisição física RAW, verificação SHA-256. Habilite **Retain originals** antes da varredura para disponibilizar os bytes para exportação; use um destino autorizado e separado. A formatação é uma operação separada pelo diálogo do Windows, não uma sanitização segura.
- Execute SETUP_AND_BUILD.BAT na pasta existente, mantendo .deps, os modelos e as bibliotecas. O setup utiliza vcpkg 2026.10.16, ONNX via NuGet e acrescenta FFmpeg. Dependências compatíveis já instaladas podem ser reutilizadas; não há garantia de que nenhuma será recompilada.
- Seis testes portáveis C17 passaram em Linux. A compilação Win32, o BAT, a inferência, a aquisição física e a interface não foram validados integralmente em Windows. Vídeos têm amostragem de quadros, não player completo. Não é ferramenta pericial certificada. Consulte as limitações em PRIVACY.md e teste primeiro com dados sintéticos.

---

## 0.7.1 — Original logo in the main window

The supplied MARCAFINAL.webp is preserved in resources/. Its 1024 × 442 bitmap is composited on white without cropping or altering the design, and embedded by the Windows resource compiler. No extra runtime dependencies or external logo file are needed. The main window reserves a header above the original controls. Run SETUP_AND_BUILD.BAT as before. Windows UI/build validation remains pending.

# SlamThatPorn 0.7.0 — código-fonte experimental

C17, Win32 x64, GPL-3.0-or-later. Implementação experimental, não um produto forense validado. A interface e o scanner Windows ainda não foram compilados/testados em Windows. Os testes portáveis de núcleo podem ser executados em Linux.


## Comece aqui (0.7.0 — setup completo)

Extraia o ZIP num PC Windows x64 de desenvolvimento e execute **SETUP_AND_BUILD.BAT**. A rotina solicita confirmação, usa o Windows App Installer/winget para instalar Git, CMake, Python 3.11 x64 e Visual Studio 2022 Build Tools com SDK quando ausentes, prepara vcpkg (tag 2025.02.14), libarchive, ONNX Runtime 1.20.1, PDFium 157.0.8086.0 (x64 sem V8, SHA-256 publicado verificado), compila o The Sleuth Kit 4.12.1 com MSBuild v143 (Release_NoLibs x64, CRT /MD), exporta e testa o modelo ONNX, executa CTest e reúne o pacote portátil. TSK e modelo são obrigatórios; não há fallback automático para um scanner reduzido. Downloads e ferramentas são armazenados em `.deps` e podem ser reutilizados. Consulte `SETUP_BUILD.log` em caso de falha. O App Installer/winget e PowerShell precisam estar disponíveis no Windows; instaladores podem solicitar elevação ou reinício. Conexão e espaço livre de vários GB necessários. Se uma versão antiga de CMake já estiver no PATH, atualize-a. Nenhum EXE ou modelo acompanha este ZIP.

Não execute o setup no computador examinado. A pasta `portable` é o resultado esperado. `BUILD_COMPLETE.txt` somente aparece após as verificações do setup; não é certificação forense. Não testamos o setup em Windows. O build TSK sem dependências opcionais suporta disco físico/RAW, não habilita aquisição E01 nem formatos de contêiner VMDK/VHD. Os hashes registrados não são autenticação independente. O módulo de dispositivos móveis foi acrescentado nesta revisão. O restante da documentação descreve as capacidades do scanner 0.4.

## Acesso físico (novo em 0.4)

1. Em Windows x64, execute o EXE compilado com privilégios administrativos quando a leitura física exigir. Conecte um dispositivo próprio/de teste e um segundo dispositivo para saída.
2. Selecione Deep Scan ou Ultra Deep Scan (com SDK TSK), ou Disk signatures (images) / Disk signatures + archives (sem TSK).
3. Clique em Physical... e escolha o dispositivo pelo número, capacidade e tamanho de setor. A enumeração tenta PhysicalDrive0 até PhysicalDrive63; apenas dispositivos que puderem ser abertos e consultados aparecem. Desconecte e reconecte dispositivos apenas com a varredura encerrada, confira o número no Gerenciamento de Disco e selecione novamente. A geometria é reconfirmada ao abrir, mas não constitui identificação inequívoca por número de série.
4. Escolha o destino em outro disco físico. Clique SCAN e confirme a autoridade legal. A leitura não exige criar RAW/DD antes da análise.

O novo `disk_reader.c` usa CreateFileW com GENERIC_READ, IOCTL_DISK_GET_LENGTH_INFO, IOCTL_DISK_GET_DRIVE_GEOMETRY e IOCTL_STORAGE_GET_DEVICE_NUMBER, SetFilePointerEx e ReadFile. A camada de leitura usa offsets de 64 bits e cache alinhado de 1 MiB em VirtualAlloc, para acomodar pedidos não alinhados dos parsers e setores lógicos de 512/4096 bytes. O leitor é usado sequencialmente pela thread de varredura. O TSK recebe a capacidade e geometria reais e interpreta MBR/GPT e sistemas de arquivos suportados. Sem TSK, a busca por assinaturas lê diretamente o dispositivo inteiro; não identifica alocação/exclusão. Erros de leitura interrompem a varredura bruta; erros de intervalos TSK são registrados como cobertura incompleta. Não há bypass de criptografia, reconstrução arbitrária de fragmentos ou recuperação de setores descartados por TRIM.

A proteção de destino compara o número do disco físico aberto com todos os extents do volume de destino. Caso a origem seja uma imagem, mantém a comparação entre extents dos volumes. Falha de consulta implica recusa. Não garante rastreamento do armazenamento subjacente de discos virtuais, Storage Spaces, RAID ou MPIO; não use esses arranjos para a proteção pericial. Não é um bloqueador de escrita e não impede escritas do SO. O cache pode representar dados de instantes distintos em um disco ativo. Para perícia formal use mídia de teste primeiro, bloqueador físico e aquisição validada.

**Estado de validação:** a lógica de planejamento de leitura e o motor de carving foram testados em Linux. As chamadas Win32, TSK e ONNX não foram executadas neste ambiente. O código não é um EXE validado nem comprova acesso físico bem-sucedido em Windows.

## O que está implementado no código
- Simple Scan de pastas explicitamente selecionadas, somente arquivos existentes, sem seguir reparse points internos.
- Archive Scan (subset do Ultra Deep Scan): ZIP, 7z, RAR, TAR/TAR.GZ reconhecidos por assinatura e interpretados pelo libarchive. Limitações de formato/criptografia se aplicam. Sem extração em disco; até 64 MiB por arquivo ou entrada, 256 MiB de dados descompactados por arquivo externo, 5000 entradas e três níveis de compactação. Não há sandbox de decodificador.
- Imagens JPEG, PNG, GIF, BMP e TIFF via WIC, WEBP/AVIF dependem dos codecs WIC efetivamente instalados. Até 32 quadros/páginas WIC, até 50 megapixels por quadro. Arquivos não reconhecidos são ignorados, sem promessa de cobertura completa.
- ONNX local CPU, modelo Falconsai binário (normal/NSFW), limiar ajustável. O script prepara tensor NCHW float32 [1,3,224,224] e logits [1,2]; WIC usa interpolação linear aproximada, não é reprodução bit a bit do preprocessor PIL. Nenhum modelo incluído; não há NudeNet ou detector de atividade sexual separado.
- CSV UTF-8 com SHA-256 dos bytes classificados, hash do modelo, score, limiar e erros. Hash separado do CSV após releitura; não é verificação de cópia de mídia, pois não exporta mídia. Interface virtual mostra resultados candidatos e erros; CSV contém resultados analisados.
- Origem aberta sem acesso de escrita; destino exigido em outro disco físico conforme IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS. Se não for possível mapear (incluindo alguns USB/removíveis, volumes virtuais/rede), aborta. Não é um bloqueador forense físico, não é proteção contra adversário com acesso concorrente ao SO. Não testar com evidências originais.
- Aviso legal BR/EUA, cancelamento cooperativo, worker thread, prévias sensíveis ocultas por padrão e sem exportação automática de mídia. Relatórios não criptografados.

## Deep Scan e Ultra Deep Scan (novos)
- **Deep Scan (disk / image)**: selecione uma imagem não segmentada `.raw`, `.dd` ou `.img`, com setores lógicos de 512 bytes. A imagem deve conter um sistema de arquivos reconhecido pelo The Sleuth Kit (TSK) 4.12.x ou uma tabela de partições reconhecida contendo tais sistemas. A aplicação abre somente um handle `GENERIC_READ`, sem compartilhamento de escrita/exclusão, e entrega os bytes à API externa de imagem do TSK; não reabre a origem por nome. Para discos físicos, selecione Physical...; a origem é aberta diretamente com GENERIC_READ e compartilhamento de leitura/escrita (necessário para o dispositivo), sem solicitar permissão de escrita. A leitura física normalmente exige administrador. Não monta a imagem.
- Percorre nomes e metadados alocados e não alocados com TSK; descarta nomes apagados cujo registro já foi reutilizado. Os candidatos recuperados são rotulados `deleted_candidate`, com offset do sistema de arquivos e inode. O conteúdo pode estar sobrescrito ou parcialmente reutilizado; o hash comprova os bytes lidos, não a identidade histórica do arquivo. Não examina todos os atributos NTFS alternativos.
- File carving: examina intervalos contíguos de blocos de conteúdo não alocados reportados pelo TSK. Busca assinaturas JPEG, PNG, WEBP e BMP; tenta obter o comprimento pelos campos estruturais e encaminha os bytes ao decodificador WIC e ao modelo ONNX. Arquivos aceitos são rotulados `unallocated_carve`, com offset absoluto em bytes e comprimento. Não junta blocos separados, não reconstrói arquivos fragmentados arbitrariamente e não comprova que um candidato tenha sido apagado. Espaço fora das partições, slack, blocos de metadados, discos criptografados, SSD/TRIM e tabelas de partição não reconhecidas ficam fora da cobertura ou limitam a recuperação. Não há fallback silencioso para declarar dados apagados.
- **Ultra Deep Scan (disk / image)**: inclui tudo acima e examina ZIP, 7z, RAR e TAR/TAR.GZ localizados por metadados; também tenta carving de ZIP convencional (sem ZIP64, sem volumes múltiplos) e 7z contíguos. RAR e TAR.GZ sem metadados ainda não possuem carving próprio. O libarchive valida/interpreta os contêineres, com os limites da versão anterior. O rótulo `!/` separa a origem e os membros internos no CSV. Senhas não são quebradas.
- **Archive Scan (folder)** permanece disponível para análise de arquivos existentes e seus compactados sem imagem RAW. Simple Scan permanece inalterado. Relatórios em outro disco físico e nenhum conteúdo de mídia exportado automaticamente. Candidatos acima de 64 MiB não são classificados; carving não tenta reconstruir objetos acima desse limite. As assinaturas podem gerar candidatos falsos, e o motor pode ignorar itens internos de um objeto já reconhecido. Cancelamento cooperativo e registros de falhas de cobertura são mantidos. A busca pode ser lenta em imagens muito grandes ou corrompidas.
- Para usar Deep/Ultra, escolha o modo antes de Browse ou Physical..., selecione a imagem RAW ou o disco autorizado e depois uma pasta de destino em outro disco físico **em relação à origem**. Trabalhe com uma cópia adquirida por ferramenta externa; a aquisição ainda não foi implementada. As leituras não conferem a autenticidade da imagem inteira: obtenha e verifique seu hash de aquisição por procedimento separado.

## O que falta
RAW/E01 Forensic Acquisition, Internet Scan e caches, ADB (USB/Wireless), acesso físico à memória interna de celulares, integração libimobiledevice, mídia de vídeo, NudeNet, carving de PDF por assinatura, relatórios PDF/PNG e ISO e exportação de evidências, isolamento multiprocessos, GPU, testes Windows e validação pericial. O protótipo não apresenta botões fictícios para esses modos.

## Compilação no Windows

Use SETUP_AND_BUILD.BAT, não BUILD.BAT diretamente. BUILD.BAT é a etapa interna e exige TSK, SDK ONNX, SDK PDFium, vcpkg e modelo preparados. O setup configura as variáveis na sessão; não é necessário defini-las manualmente. O procedimento usa a solução MSVC oficial do TSK com configuração Release_NoLibs e ajusta a biblioteca estática para /MD. As licenças das dependências devem ser auditadas antes de qualquer redistribuição de binários; a licença GPL do código próprio não garante compatibilidade automática com todos os componentes do TSK.

## Modelo de IA (desenvolvimento)
Use Python 3.11 em ambiente virtual com `pip install -r tools/requirements.txt`. Obtenha o SHA exato da revisão desejada de https://huggingface.co/Falconsai/nsfw_image_detection e execute explicitamente:
```
python tools/export_model.py --revision SHA_DE_40_CARACTERES
```
O script baixa o modelo nessa etapa, exporta ONNX, testa equivalência numérica PyTorch/ONNX e registra proveniência. Ainda não foi executado aqui. Copie models/nsfw.onnx para portable/models/nsfw.onnx; preserve o arquivo de proveniência e licenças. A aplicação não baixa modelos. Pesos e bibliotecas são fornecidos separadamente pelo usuário.

## Teste inicial recomendado
Use duas unidades físicas de teste (não evidência real); uma pasta com imagens neutras e material sintético autorizado e um destino externo. Verifique o bloqueio para duas partições do mesmo disco, arquivo CSV e hash (`certutil -hashfile caminho.csv SHA256`), cancelamento, arquivo corrompido, ZIP aninhado e limites. Teste falsos positivos/negativos com conjunto adequado e documentado. Um score não é uma probabilidade calibrada nem prova de crime ou visualização. Não eleve privilégios por padrão. Não use com arquivos não confiáveis antes de implementar sandbox e fuzzing.

## Testes portáveis
```
cmake -S . -B build-test
cmake --build build-test
ctest --test-dir build-test --output-on-failure
```
Testes de softmax, escape CSV, orçamento de arquivos compactados e carving com bytes sintéticos: assinaturas que atravessam janela de 1 MiB, marcador JPEG interno, limites do intervalo, ZIP/7z, erro de leitura e cancelamento. Não validam Win32, ONNX, WIC, libarchive nem a integração TSK. Para validar o Deep/Ultra no Windows, crie uma imagem de teste contendo imagens neutras conhecidas (existentes, excluídas, fragmentadas, sobrescritas e ZIP aninhado), preserve hashes antes de excluir, adquira a imagem de teste com ferramenta validada e compare a cobertura e os hashes com referência independente (por exemplo, ferramentas TSK). Inclua uma partição não suportada, um arquivo malformado, cancelamento e tentativa de salvar em outra partição do disco que contém a imagem. Verifique o SHA-256 integral da imagem antes/depois externamente. Não utilize em evidência real até finalizar validação e isolamento dos parsers.

Consulte PRIVACY.md, THIRD_PARTY_NOTICES.md e LICENSE. O licenciamento do código próprio é GPL-3.0-or-later; a distribuição de dependências exige auditoria. O projeto não foi certificado para uso pericial.


## Grade de miniaturas e visualizador (0.6.1)

- A lista Win32 alterna entre grade de miniaturas (padrão) e detalhes. Selecione um resultado para exibir a ficha à direita. Marque **Show sensitive previews** e confirme a autorização para visualizar a mídia; desmarque para ocultar. Resultados abaixo do limiar, salvo parciais/erros, continuam apenas no CSV.
- Miniaturas e visualizador usam os pixels obtidos diretamente dos bytes efetivamente examinados, sem reabrir caminhos fictícios nem gravar na origem. Os pixels são guardados temporariamente no destino autorizado. Isso cobre imagens de arquivos normais, membros de compactados e candidatos recuperados via TSK ou carving quando decodificáveis. Para GIF/TIFF, o quadro/página apresentado é o de maior pontuação entre as amostras analisadas, não uma animação.
- PDFs reconhecidos pelo cabeçalho são analisados nos modos de pasta e de metadados TSK, inclusive membros de compactados. PDFium rasteriza em memória até 32 páginas uniformemente distribuídas, com lado máximo de 640 pixels; a IA classifica as páginas renderizadas, e a miniatura representa a página com maior score. PDFs que excedem a amostragem são registrados como parciais. PDFs protegidos por senha e corrompidos podem falhar; não há quebra de senha. Não há carving de PDF sem metadados nesta versão.
- O visualizador informa índice de página/quadro, total, bytes, score agregado, SHA-256 e caminho/rótulo de origem. **< Page / Page >** permite renderizar outras páginas, após terminar a varredura, se os bytes do PDF tiverem sido armazenados no cache temporário. Páginas navegadas manualmente não são necessariamente classificadas pela IA. O score continua sendo o agregado da amostragem original. O limite anterior de 64 MiB por arquivo permanece.
- Grade virtual Win32 (`LVS_OWNERDATA`): os resultados visíveis solicitam miniaturas por `LVN_GETDISPINFO`, com 512 posições reutilizáveis por LRU. Quando uma posição é substituída, a miniatura anterior sai da lista de imagens; ao voltar, é reconstruída sob demanda. Não existe mais o limite de 512 prévias por varredura nem o orçamento acumulado de 96 MiB. O limite anterior de 10 mil linhas também foi removido. A lista ainda está sujeita à RAM dos metadados, ao limite do controle Win32 e ao espaço em disco.
- Cache temporário `*.preview-cache` exclusivamente no destino previamente validado como disco físico diferente. Contém pixels até 640 px e os bytes de PDFs com prévia disponível. O operador é informado antes da análise. Um handle compartilhado com referências mantém o cache durante a sessão; leitura e escrita são sincronizadas. Não guarda os arquivos originais de imagens. O visualizador carrega somente o item selecionado e, ao navegar, uma página e os bytes temporários de um PDF. A entrega síncrona de resultados limita o acúmulo de mensagens.
- O cache não tem criptografia própria e pode conter material sensível mesmo com prévias ocultas. Use um destino criptografado e autorizado; o cache é aberto com exclusão ao fechar o último handle (não é apagamento seguro). Falhas de criação/escrita e entrega de resultados interrompem a varredura com aviso de saída possivelmente incompleta. Falhas de leitura de prévias aparecem como indisponíveis. Não há garantia de ausência de vestígios no SO ou no destino. O cache pode crescer conforme a quantidade de resultados/PDFs; não é um contêiner de evidência, não deve ser distribuído.
- As prévias de WEBP/AVIF dependem dos codecs WIC presentes. A reprodução de vídeos, o navegador interno de árvores de compactados, aquisição E01/RAW e exportações PDF/PNG/ISO seguem pendentes. PDFium aqui serve para leitura de PDF, não emissão de relatórios.

## Setup PDFium

O setup baixa o pacote `pdfium-win-x64.tgz` da versão fixa `chromium/8086` do repositório bblanchon/pdfium-binaries, valida o SHA-256 publicado `1fd8af952832dbb0eb16d9249f68fe09e5f5ebf7c3dd9f6066ea2720cc28487d`, extrai os headers, biblioteca de importação e DLL, configura o CMake, compila e executa CTest. A DLL deve ser copiada ao lado do executável na pasta portable. Não requer instalação de leitor PDF. O script usa o WinGet existente para ferramentas de build, pode precisar de consentimento administrativo/reinício, e precisa de internet e espaço livre no PC de desenvolvimento. Não rode no computador periciado. As dependências antigas mantêm suas próprias limitações. Não há verificação por assinatura digital de todos os downloads. A compilação integral do Windows não foi executada neste ambiente.

## Validação 0.6.1

Cinco testes portáveis C17 em Release (núcleo, carving, alinhamento, dimensões e cache LRU). O teste LRU simula 100 mil itens para frente e para trás e verifica reutilização e invalidação de slots. O teste Windows de armazenamento temporário e o teste de PDF são incluídos no CTest, mas ainda não executados no Windows. O teste PDF realizado na versão 0.6 permanece como registro histórico (sem alterações no motor PDFium). Não valida a interface Win32, dependências binárias, inferência ou disco físico. Veja TEST_RESULTS.txt.


## Celulares e tablets (0.7.0 — WPD / MTP / PTP)

1. No aparelho próprio ou autorizado, desbloqueie a tela e permita transferência de arquivos (MTP) ou fotos (PTP). Conecte por USB. O Windows deve reconhecer o aparelho via WPD. Alguns dispositivos, inclusive iPhone/iPad, exigem confirmação de confiança e drivers disponíveis no sistema.
2. Selecione **Mobile Simple (MTP/PTP)** ou **Mobile Archives (MTP/PTP)**. Clique em **Mobile...**. Escolha o aparelho, o armazenamento compartilhado e a pasta; confirme **Scan this folder/storage** para delimitar o escopo. Se alterar o modo, selecione novamente a origem.
3. Selecione uma pasta de destino em outro dispositivo físico, confirme autorização e clique em SCAN. O código exige um volume Windows mapeável e a confirmação expressa de que não é a mesma mídia. Como WPD é uma interface de objetos, não é possível obter a mesma garantia automática de comparação de discos físicos em caso de armazenamento exposto simultaneamente por outra interface. Não use um cartão do próprio telefone como destino.
4. O adaptador solicita `WPD_CLIENT_DESIRED_ACCESS=GENERIC_READ` e obtém recursos somente via `STGM_READ`. Não solicita escrita, não instala nada no aparelho e não habilita a depuração USB. O operador seleciona o escopo; a identidade persistente da pasta é revalidada ao iniciar a varredura. Alguns drivers não fornecem identidade persistente ou alteram IDs; nesse caso, a seleção/varredura é recusada.
5. Arquivos expostos pelo driver são examinados por assinatura, em memória, pelo mesmo pipeline de imagens, PDF, compactados (somente Mobile Archives), ONNX, SHA-256, miniaturas e visualizador. O CSV identifica a origem WPD e o ID do objeto; o hash corresponde aos bytes disponibilizados pelo protocolo, não a um hash físico do armazenamento. O limite de 64 MiB por arquivo e os limites de PDF/compactados continuam. Não há vídeos. O cancelamento é cooperativo e uma chamada bloqueada no driver pode atrasá-lo.

MTP/PTP são acessos lógicos, não setores físicos. Não há acesso a arquivos excluídos, partições privadas, apps protegidos, credenciais, criptografia ou bypass de desbloqueio. Um cartão microSD conectado em leitor (ou dispositivo que exponha USB Mass Storage) continua acessível pelos modos físicos anteriores. Pastas de backup já acessíveis no PC podem ser examinadas no modo de pasta; não há aquisição ou interpretação específica de backups móveis. ADB USB/Wireless e integração iOS específica permanecem pendentes. iPhone/iPad só oferecem o que o driver PTP/WPD expuser, normalmente fotos/vídeos; não é suporte garantido a todos os modelos.

A aplicação continua em C17; somente o adaptador COM WPD usa C++17 (WRL do Windows SDK). Não adiciona DLL de terceiros. SETUP_AND_BUILD.BAT continua instalando o compilador e SDK, agora verifica headers WPD e biblioteca PortableDeviceGuids.lib. A compilação e testes no Windows e com aparelho real não foram executados. Consulte https://learn.microsoft.com/en-us/windows/win32/api/portabledeviceapi/nf-portabledeviceapi-iportabledevice-open e https://learn.microsoft.com/en-us/windows/win32/api/portabledeviceapi/nf-portabledeviceapi-iportabledeviceresources-getstream.

## Correção de progresso 0.8.1

- Barra Win32 determinística 0–100, com texto numérico sempre visível; não usa PBS_MARQUEE.
- Simple Scan e MTP/PTP: inventário inicial e contagem de arquivos processados, inclusive os ignorados. O inventário pode manter o indicador em 0% até conhecer o total.
- Deep/Ultra Deep Scan TSK: progresso estimado por partição, com metade dos pontos para o percurso de metadados (inventário e processamento) e metade para a cobertura de posições de blocos e carving. Partições têm pesos iguais; não é uma medida de tempo nem de bytes totais efetivamente lidos. O percurso de blocos também considera posições alocadas, sem fazer carving nelas. A contagem inicial pode aumentar o tempo de preparação. A barra pode ficar estacionária durante um arquivo grande ou a enumeração de uma longa faixa livre, até começar seu carving.
- Scan por assinatura RAW/físico: avanço em bytes do intervalo examinado.
- 99% máximo até finalizar com sucesso o relatório e sua verificação. Cancelamento/falha não indica 100%.
- Não há novas dependências. Preserve .deps, models e build-full. Execute SETUP_AND_BUILD.BAT após aplicar o patch e abra portable/SlamThatPorn.exe (não o EXE antigo).
- Validação desta correção: 7/7 testes CTest portáveis em Linux Release, incluindo o novo teste de cálculo de progresso. A interface, integração TSK/WPD e compilação integral em Windows não foram executadas neste ambiente.


### 0.9.1 — Deep Scan activity hotfix

Deep/Ultra Deep filesystem scanning uses a single directory walk, without a preliminary inventory. Results are delivered during this walk. Overall progress is a partition-size-weighted **stage estimate** (metadata half, block scan half), not a measured percentage of disk bytes read. The metadata phase has no known denominator; its live activity line shows cumulative directory entries visited and bytes delivered by the TSK external reader, which can include repeated reads. The bar can remain stationary during this phase. Errors or unsupported partitions continue to mark coverage incomplete, not successful. Cancellation is checked before each external read; an already pending synchronous Windows device read can still delay cancellation. All hashing, source read-only controls, retention, and export logic are unchanged.

### Source selection hotfix (0.9.1)
Changing scan mode no longer clears the selected source or its physical/mobile identity. Cancelled source selection preserves both the source and mode. A mismatched source/mode is rejected before scanning; select a compatible mode or explicitly choose a new source. This patch also includes the Deep Scan progress fix.

### 0.9.1 — Preview / physical I/O fix

Physical reads now use sixteen 64 KiB LRU windows for small requests and an aligned 1 MiB scratch buffer for bulk transfers. RAW images use their existing direct reader. This does not skip any file headers or signatures, and does not change the hashing, preview decoder, or export policy. The Deep Scan status distinguishes visited directory entries, recognized headers (including archives and carved candidates), media rows published, TSK requested bytes, and successful bytes read via the source handle (not unique bytes; OS/device caching may still apply). Directory traversal may still take time before the first media is found; a video may take time to hash and retain. A zero media count is not proof of no media on disk. Use Recovery only + All results for a comparison and read the CSV for coverage errors. The portable version remains 0.9.1. This update incorporates Source Fix and Deep Scan Fix. Portable tests cover LRU and aligned read planning, not Windows hardware performance.

### Disk Manager - Format dialog correction (0.9.6)
The graphical Windows Forms dialog offers GPT/MBR, NTFS/exFAT and Quick Format, Full Format or Zero Fill. No existing partition is removed before explicit typed confirmation and renewed disk identity verification. Format-Volume targets the newly verified partition directly. The source, system and application disk protections remain active. The console continues to show operation progress and errors. Windows execution has not been validated. Test on disposable USB media only.


## Performance / preview / signature progress fix

Performance / preview / signature progress fix (0.9.6)
- Disk signatures reports cursor with 0.001% resolution, scanned MiB, physical read volume, bounded candidate count and bad sectors. Source read volume may exceed cursor due to rereads and validation. 100% only on successful completion. A blocked driver call still cannot be reported as progress.
- Signature matching uses first-byte dispatch and skips proven all-zero start positions; matching and validation rules are unchanged. Progress callback before candidate validation.
- Stable result identity avoids closing detached previews on unrelated result updates. Recovery-only video reuses decoded preview; positioned cache I/O reduces shared seek contention.
- Full source; preserves FormatDialogFix. No new dependencies. Extract over existing sources, retain .deps and models, run SETUP_AND_BUILD.BAT, open portable-0.9.6\DiscoveringSecrets.exe.
- Linux portable C17 tests 11/11 passed, including monotonic cursor / pre-candidate callback test. Synthetic 256 MiB all-zero RAW, release rawprobe, one run per build: previous 1.44 s, new 0.21 s. Not a physical-disk or AI benchmark. Windows compilation, preview, playback, GPU and disk I/O not validated. Use lab media only.


## 1.0.6 — Automatic thumbnails
Quick modes enumerate without decoding file contents for thumbnails on the scanner thread. With Show sensitive previews enabled, displayed still images up to 64 MiB are decoded automatically in one background worker. Selecting a video requests one frame (32 MiB logical read budget and a decoder deadline); no bulk video decode, AI or file hash in quick modes. The original read-only source handle remains retained until results are cleared; each preview opens independent TSK metadata contexts and checks inode, sequence, allocation state and size. Source data can change and deleted media may be unrecoverable. Preview failure is not proof of corruption. No new dependencies. Deep Scan/AI modes retain their prior analysis semantics.

## 2.0.1 — AI controls
One AI selector with Threshold % beside it: Full AI, Fast AI, Images Only AI, Recovery only. Images Only AI does not submit videos/PDFs for inference; previews and recovery are unchanged. Threshold is 1–99, default 80. Windows integration is untested.
