# Pelagic

Fork do OrcaSlicer (base **v2.5.4**) para impressoras Flashforge, com o plugin oficial de rede da Flashforge e uma interface de controle da maquina melhorada. Licenca do codigo: AGPL-3.0 (herdada). Creditos: Slic3r > PrusaSlicer > Bambu Studio > OrcaSlicer > Pelagic. A camada Flashforge se baseia em `FlashForge/Orca-Flashforge` (AGPL-3.0).

## Regras do projeto
1. **Nenhuma build ou release sem o plugin oficial.** `scripts/require-plugin.sh` valida existencia, hash (`plugin.lock`) e arquitetura; build, empacotamento e release devem chama-lo.
2. **Uma unica versao instalada** em `/Applications/Pelagic.app`; cada build substitui a anterior. Artefatos de build ficam em uma pasta unica e descartavel.
3. **Color mixing: so o do Orca.** Nao portar a quantizacao/mistura de cor do Flash Studio.
4. **Controle da maquina: todos os recursos do Flash Studio**, entregues via `IPrinterAgent` (ver abaixo).
5. O plugin oficial (proprietario, sem modificacao) fica no repositorio em `third_party/flashforge/`, por decisao do dono; ver `third_party/flashforge/NOTICE.md`. O hook `pelagic/hooks/pre-push` impede publicar qualquer versao sem ele.

## Arquitetura alvo
```
Orca 2.5.4 core
 └─ NetworkAgentFactory ── FlashforgePrinterAgent (IPrinterAgent)
      ├─ FlashNetworkIntfc  ──dlopen──► libFlashNetwork.dylib (oficial, API v3.x)
      └─ Painel "Maquina": status, temperaturas, luz, filtro de ar, mover/extrudar/home,
         camera, time-lapse, arquivos, IFS/estacao de material, detecao de placa e 1a camada, erros
```
Achados tecnicos:
- O plugin instalado reporta 3.6.0 e exporta as 108 funcoes da API publica 3.0.0 mais 51 novas. O loader publico exigia versao exata "3.0.0"; o do Pelagic aceita qualquer 3.x.
- **O header publico (3.0.0) esta defasado em relacao ao plugin 3.6.0.** `fnet_dev_detail_t` ganhou um campo `long long capability` entre `extrudeCtrl` e `location` (todo o resto desloca 8 bytes; o struct tem 608 bytes). Isso foi descoberto desmontando `fnet_freeDevDetail` e `HttpStrProc::getLanDevDetail` e confirmado por `pelagic/tests/plugin-abi/run.sh` (impressora falsa em 127.0.0.1:18898 + chamadas reais ao plugin, conferindo leitura do detail, JSON dos comandos de controle e upload). O agente ainda recusa ler o detail se o bloco alocado pelo plugin for menor que o esperado.
- A API LAN e HTTP simples na porta 8898 (`/detail`, `/control`, `/uploadGcode`, `/printGcode`), identificada por numero de serie + codigo de acesso. O plugin e o cliente dessa API; o Pelagic nao a reimplementa.
- Plugin e `FLASHNETWORK9.DAT` (o .DAT que o plugin aceita) vao para `Contents/MacOS` e `Contents/Resources/data` via `pelagic/scripts/bundle-plugin.sh`.

## Roteiro
- [x] Fork publico `guguerino/pelagic`, base v2.5.4, remote `upstream`
- [x] Nome, logo, splash, icone, paleta
- [x] Portao do plugin (`plugin.lock` + script)
- [x] Obter/validar dylib arm64 oficial (3.6.0, mesmas exportacoes)
- [x] Build nativo arm64 do Orca 2.5.4 (deps 12 min, slicer ~15 min). Medicao de desempenho contra o Flash Studio: pendente
- [x] Rebrand no codigo (nome, bundle id, icones, splash, cores)
- [x] `FlashforgePrinterAgent` (descobrir, conectar, status, controles, envio de 3mf) - validado contra impressora falsa; falta validar em impressora real
- [x] Painel "Maquina" (Ajuda > Painel da maquina Flashforge): status, temperaturas, ajustes, acessorios, movimento, IFS, arquivos. Pendentes: camera embutida, time-lapse (API de nuvem)
- [x] Empacotar (plugin + DAT validados pelo lock), assinar ad hoc e instalar como unica versao: `pelagic/scripts/install.sh` -> `/Applications/Pelagic.app`
- [x] Conta Flashforge (login por senha ou SMS via plugin oficial, sessão no chaveiro `Pelagic/Flashforge`, lista/vínculo de impressoras, pedido de login ao abrir). Controle remoto pela nuvem (MQTT, `fnet_createConnection`) ainda não implementado.
- [x] Aba Device como hub de máquinas: preset Flashforge abre o controle embutido; senão "Selecione sua máquina" (marcas, conta, adicionar impressora); enviar impressão abre a aba Device
- [x] Rebrand visual completo (textos traduzidos e originais via `I18N::pb`, logos, ícones, assistente de instalação)
- [ ] Validar em impressora real (conectar com IP, serie e codigo de acesso; testar cada controle e o envio de 3mf)
- [ ] Camera embutida no painel, time-lapse (exige login na nuvem Flashforge), mapeamento IFS no Device tab padrao


## Auditoria de funcionalidades (20/12/2026)
Legenda: OK = verificado aqui; ? = implementado, falta teste com hardware/uso real.

| Área | Estado | Evidência |
|---|---|---|
| Fatiamento (CLI, mesma engine do Orca 2.5.4) | OK | G-code idêntico ao do Orca instalado (0 linhas de diferença fora de comentários) |
| Desempenho de fatiamento | OK | OBJ escalado 4x: Pelagic 0,41 s vs Orca 0,43 s (3 execuções); memória igual (~175 MB) |
| Pelagic ocioso (GUI) | OK | ~580 MB RSS, ~1% CPU |
| Plugin oficial Flashforge (carrega, 3.6.0) | OK | log do app + teste ABI com impressora falsa (`pelagic/tests/plugin-abi`) |
| Login Flashforge (senha, SMS, Google/Apple via VoxelShare) | OK | sessão aberta e token no chaveiro; restauração no próximo início depende de autorizar o chaveiro |
| Descoberta de impressoras na rede | OK | Creator 5 aparece na lista |
| Conectar (código de acesso → status) | ? | pede o código na primeira vez; precisa do código real |
| Controles (temperaturas, movimento, luz, IFS, arquivos, enviar/pausar/cancelar) | ? | só contra impressora falsa |
| Duplicar objeto (Ctrl+Shift+D, menu, botão direito) | ? | compila; falta uso na GUI |
| Controle remoto pela nuvem (MQTT), câmera, time-lapse | pendente | não implementado |
| Anycubic | pendente | só perfis de fatiamento; sem agente |

## Estado em 20/12/2026 (noite)

**Controle pela conta (nuvem)** funciona: token -> `getMqttConfig` -> `createConnection` -> topicos de usuario/comum -> `SYNC_LOGIN` -> topico do dispositivo -> `UPDATE_DETAIL` a cada 4 s. No plugin 3.6.0 o cabecalho publico (3.0.0) esta defasado: `fnet_conn_write_data_t` tem 8 bytes `reserved` antes de `qos` (40 bytes) e o enum de leitura mudou (DEVICE_DETAIL = 9, UPDATE_NOTIFY = 1, APP_SLICER_SYNC = 3, SYNC_LOGIN_INFO = 4, SLICE_STATE = 11, UPLOAD_LOG = 14).

**Camera**: o detalhe traz `cameraStreamUrl` (HLS `.m3u8`, H.264 640x480). O ffmpeg embutido nao tem demuxer HLS e o WKWebView falha; usamos AVPlayer nativo (`PelagicHlsPlayer.mm`). Comando de abertura: `FNET_CONN_WRITE_CAMERA_STREAM_CTRL` (so nuvem). O stream leva 10-15 s para iniciar.

**Interface**
- Tema Pelagic aplicado ao app todo (paleta em `pelagic/branding/BRAND.md`; `StateColor.cpp`, ImGui, SVGs, CSS web, textura da mesa Flashforge propria).
- Widgets proprios em `PelagicUi.{hpp,cpp}` (Button, Bar, Pill, Nav, Slider, Toggle, Stepper). Painel da maquina: `PelagicMachineFrame`; hub de marcas: `PelagicDeviceHub`; conta: `PelagicAccount`.
- Idioma padrao pt_BR (catalogo carregado como `Pelagic.mo`; o `install.sh` copia/compila). Dicas diarias e janela de G-code desligadas por padrao. Aba Calibracao (assistente Bambu) removida.
- Assinatura estavel: `pelagic/scripts/setup-signing.sh` (uma vez) e `install.sh` assina com "Pelagic Local Signing" para o Chaveiro nao pedir senha a cada instalacao.

**Ferramentas de verificacao**
- `PELAGIC_DEMO=1`: o painel abre com uma impressora de demonstracao (sem rede nem conta).
- `pelagic/scripts/ui-tour.sh <pasta> [modelo]`: percorre as abas, fatia o modelo e captura cada janela do Pelagic (e as 6 paginas do painel, identificadas pelo titulo).

**Contas e nuvens por marca** (aba Dispositivo > Contas; detalhes em `pelagic/PLANO-MULTIMARCA.md`)
- Flashforge: plugin oficial (nuvem + LAN + camera). Bambu Lab: plugin de rede da Bambu, instalado so quando o usuario pede (nunca como popup).
- Creality: `Utils/CrealityCloud` (login, lista, comandos HTTP; estado ao vivo por MQTT em `Utils/MqttLite`). Anycubic (experimental): `Utils/AnycubicCloud` (login na pagina da Anycubic, estado por HTTPS a cada 30 s, comandos). Nenhum dos dois foi validado com conta real.
- Sessoes guardadas cifradas (AES-256-GCM) por `Utils/SessionStore` em `<dados>/<marca>.session`. Vista remota: `PelagicRemote`.
- Tour: `ACCOUNTS=1 pelagic/scripts/ui-tour.sh` rola ate Contas e captura `remoto_creality/anycubic.png` (demo); em tour nao ha prompt de restauracao.

**Pendencias**: envio de impressao pela nuvem a partir do fatiador (hoje so LAN); miniaturas e timelapse pela nuvem; validar Creality/Anycubic com conta real; telas derivadas do Orca (legenda do Preview, painel de configuracoes) so receberam cores/traducao.
