# Plugin de rede Flashforge (proprietario, nao modificado)

`macos-x86_64/` e `macos-arm64/libFlashNetwork.dylib` sao o plugin oficial de rede da Flashforge, copiado sem alteracoes do aplicativo
Flash Studio instalado (versao 1.7.25, API reportada 3.6.0). **Copyright da Flashforge. Nao e software livre e nao
esta coberto pela AGPL-3.0 deste projeto.** O README do projeto Orca-Flashforge descreve esta biblioteca como
"non-free" e opcional.

Ele e incluido neste repositorio por decisao do mantenedor, para que toda versao do Pelagic seja gerada e publicada
com o plugin oficial (ver `pelagic/plugin.lock` e `pelagic/hooks/pre-push`). Se a Flashforge pedir sua remocao,
sera removido. Contato: abra uma issue em https://github.com/guguerino/pelagic/issues.
