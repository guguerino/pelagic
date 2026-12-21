# Pelagic — conta e acesso remoto: Creality, Bambu Lab, Anycubic, Flashforge

Objetivo: para cada marca, o usuário entra na conta uma vez, vê suas impressoras (de qualquer lugar), acompanha
estado/progresso/temperaturas, pausa/retoma/cancela e, quando a marca permite, vê a câmera e envia impressões.
Tudo na mesma aba **Dispositivo** (lista de máquinas + seção Contas), sem telas diferentes por marca.

## 1. O que existe hoje

| Marca | Local (LAN) | Conta/nuvem | Remoto | Observação |
|---|---|---|---|---|
| Flashforge | sim (plugin oficial) | sim (plugin oficial) | sim (MQTT da nuvem) | pronto; painel próprio do Pelagic |
| Bambu Lab | sim (pelo Orca) | sim, **via plugin de rede da Bambu** (baixado em tempo de execução) | sim, via plugin | plugin ainda não instalado nesta máquina; UI "stock" do Orca |
| Creality | sim (K-series: WebSocket 9999 + Moonraker/upload) | **não** no Orca | não | só LAN hoje |
| Anycubic | **não** há agente no Orca | **não** | não | só perfis de fatiamento |

## 2. Viabilidade por marca (pesquisa em fontes da comunidade, nenhuma oficial)

### Bambu Lab — alta (usar o plugin; implementação própria só como complemento)
- Nuvem: `api.bambulab.com` (login e-mail+senha, código por e-mail ou TFA), broker MQTT `us.mqtt.bambulab.com:8883`
  (usuário `u_<uid>`, senha = token), tópicos `device/<sn>/report` e `device/<sn>/request`.
- Câmera na nuvem usa TUTK (SDK proprietário) → só o plugin oficial da Bambu faz isso.
- Comandos recentes podem exigir mensagens assinadas (autorização da Bambu) → o plugin resolve, cliente próprio não garante.
- **Decisão:** motor = plugin de rede oficial já integrado ao Orca (login, lista, status, câmera, envio). O Pelagic entrega a
  experiência: instalar o plugin com um clique, entrar/sair na seção Contas, máquinas Bambu nos cartões, barra padrão.
  Cliente próprio (login + MQTT, só status/pausar/retomar/parar) fica como fallback futuro.

### Creality — média (API não oficial, mesma da web/app)
- `POST https://id.creality.com/api/cxy/account/v2/loginV2` {type,account,password,clientId} → token + userId
  (China: `.cn`). Lista: `POST https://api.crealitycloud.com/api/rest/print/cluster/devices/getDeviceList`.
  Comandos: `POST .../api/rest/iotrouter/rpc/twoway/<tbId>` com `{"method":"set","params":{"pause":1|0,"stop":1,"lightSw":0|1}}`.
- Estado por polling (30 s), sem MQTT público. Sem câmera na nuvem (só no app) → câmera só por LAN (K-series: MJPEG).
- Risco: endpoints podem mudar sem aviso; validado pela comunidade em K1 Max; K2/Hi a confirmar com a máquina do usuário.
- **Atualização (código-fonte do Creality Print, AGPL-3.0, lido):** o app oficial usa MQTT em `tcp://mqtt.crealitycloud.com:1883`
  (`.cn` na China; só porta 1883, sem TLS), usuário `<id-do-app>:11:<versão>`, senha `<userId>:<token>`, assina
  `v1/devices/me/rpc/request/+`, registra impressoras com `addMonitorDevice` em `v1/devices/me/attributes/<id>` e recebe
  `params.deviceIoTchanged{dn, timeseries|attributes}` (responde `{"code":0}` em `rpc/response/<id>`). Implementado em
  `MqttLite` + `CrealityCloud` (tempo real; polling só como rede de segurança). Não há plugin separado a carregar: o Creality
  Print é um único executável. Risco: o token trafega sem criptografia, igual ao app oficial.
- **Decisão:** provedor próprio `CrealityCloud` (token guardado cifrado, senha nunca salva) + comandos fixos acima.

### Anycubic — média/baixa (API não oficial, em disputa)
- Web: `cloud-universe.anycubic.com`, API em `/p/p/workbench/api/...` (`/work/printer/getPrinters`, `/v2/Printer/status`,
  `/work/operation/sendOrder`), token do navegador (`localStorage["XX-Token"]`) — dá para obter com login web embutido, como na Flashforge.
- MQTT em tempo real (`mqtt-universe.anycubic.com:8883`) exige certificado de cliente que vem do app Anycubic → **não vamos
  extrair/redistribuir esse certificado**; usaremos só HTTP (polling ~30–60 s). Documentação da comunidade diz que a Anycubic tenta bloquear o MQTT.
- Login simultâneo: entrar no Pelagic pode derrubar o Slicer Next/app (aviso ao usuário).
- LAN: Kobra 3/S1 têm MQTT local TLS sem conta (fase posterior).
- **Atualização:** o Anycubic Slicer Next (instalado) traz a nuvem em bibliotecas fechadas (`libcloud_sdk_cpp`, `libcloud_mqtt`), com API C++
  instável e o certificado de cliente MQTT embutido; o repositório público do Slicer Next não contém esse código. Por isso **não** carregamos essas
  bibliotecas nem extraímos o certificado. Implementado `AnycubicCloud` (experimental): login na própria página da Anycubic (o Pelagic só lê o
  token da sessão), lista e estado por HTTPS a cada 30 s, pausar/continuar/cancelar quando a nuvem informa o trabalho em andamento.
  Campos de progresso, arquivo e temperaturas não são documentados: aparecem só se vierem na resposta.
- **Decisão:** provedor próprio `AnycubicCloud` por HTTP.

### Remoto para quem só tem LAN
Sem nuvem pública, a única via transparente é VPN para a rede de casa (Tailscale/WireGuard). Pelagic deve **detectar** que a
impressora está em outra rede e explicar em uma tela ("Acesso remoto"), não fingir suporte.

## 3. Arquitetura

`RemoteProvider` comum (marca, login/logout, `devices()`, comandos pause/resume/cancel/luz, capacidades: câmera, temperatura, envio)
→ lista unificada em "Suas máquinas" → **uma** visão remota genérica do Pelagic (estado, progresso, temperaturas, ações, banner de
bloqueio) → Flashforge segue com o painel completo; Bambu abre o monitor do Orca sob a barra Pelagic.
Seção **Contas** lista todos os provedores: estado, usuário, Entrar/Sair, "Sair" apaga token.

## 4. Fases e critério de pronto

1. **Base + Creality Cloud**: provedor, login (e-mail/senha digitados pelo usuário), lista, estado, pausar/retomar/cancelar, luz. *Pronto quando:* o usuário entra e vê a Creality Hi com estado/progresso e pausa/retoma funcionando.
2. **Bambu**: instalar plugin com um clique, entrar/sair, máquinas nos cartões, abrir monitor. *Pronto quando:* conta Bambu logada lista impressoras e abre o monitor.
3. **Anycubic Cloud (HTTP)**: login web embutido, lista, status, pausar/retomar/cancelar via `sendOrder`. *Pronto quando:* uma Kobra aparece e responde.
4. **Câmera onde existir** (Creality LAN MJPEG; Bambu via plugin), **envio de impressão** por marca, tela "Acesso remoto" (VPN).

## 5. Riscos e regras
- Nunca armazenar senha; só token, cifrado como a sessão Flashforge. Nunca registrar token em log.
- APIs não oficiais: tratar erro de forma amigável, mostrar "serviço da marca mudou" em vez de falha muda; limitar frequência (30 s).
- Não testar comandos na impressora do usuário que está imprimindo; testes de conta dependem do usuário digitar as credenciais.
- Não redistribuir certificados/binários de terceiros no repositório.
