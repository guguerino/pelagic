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
Achados tecnicos: o plugin instalado reporta 3.6.0 e exporta as 108 funcoes da API publica 3.0.0 mais 51 novas (perfis por regiao, cancelar/repetir slice em nuvem, detalhes de deteccao, mensagens do sistema, upload de logs). O loader publico exige versao exata "3.0.0": precisa aceitar >= 3.0. O plugin instalado e x86_64; build arm64 precisa de uma dylib arm64 (ver roteiro).

## Roteiro
- [x] Fork publico `guguerino/pelagic`, base v2.5.4, remote `upstream`
- [x] Nome, logo, splash, icone, paleta
- [x] Portao do plugin (`plugin.lock` + script)
- [x] Obter/validar dylib arm64 oficial (3.6.0, mesmas exportacoes)
- [ ] Build nativo do Orca 2.5.4 e linha de base de desempenho
- [ ] Rebrand no codigo (nome, bundle id, icones, splash, cores)
- [ ] `FlashforgePrinterAgent` minimo (descobrir, conectar, status)
- [ ] Painel "Maquina" com paridade total, depois melhorias
- [ ] Empacotar, assinar localmente e instalar como unica versao
