#!/bin/bash
# Pelagic: cria UMA vez um certificado local de assinatura de codigo ("Pelagic Local Signing") no seu chaveiro.
# Com a mesma assinatura em todo build, o macOS deixa de perguntar pelo Chaveiro a cada instalacao
# ("Permitir sempre" passa a valer). O certificado e so deste Mac e nao altera configuracoes de confianca do sistema.
set -euo pipefail
NAME="Pelagic Local Signing"
KC="$HOME/Library/Keychains/login.keychain-db"

if security find-identity -p codesigning 2>/dev/null | grep -q "$NAME"; then
  echo "Identidade '$NAME' ja existe. Nada a fazer."; exit 0
fi

D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
PW=$(openssl rand -hex 12)
cat > "$D/ext.cnf" <<'CNF'
[req]
distinguished_name=dn
x509_extensions=v3
prompt=no
[dn]
CN=Pelagic Local Signing
[v3]
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
basicConstraints=critical,CA:false
CNF
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$D/k.pem" -out "$D/c.pem" -days 3650 -config "$D/ext.cnf" 2>/dev/null
openssl pkcs12 -export -inkey "$D/k.pem" -in "$D/c.pem" -out "$D/id.p12" -passout "pass:$PW" \
  -keypbe PBE-SHA1-3DES -certpbe PBE-SHA1-3DES -macalg sha1
security import "$D/id.p12" -k "$KC" -P "$PW" -T /usr/bin/codesign

echo
echo "Para o codesign usar a chave sem perguntar, informe a senha do seu chaveiro de login (a senha do seu Mac)."
echo "Ela vai direto para o comando 'security' e nao e gravada em lugar nenhum."
read -r -s -p "Senha: " KCPW; echo
security set-key-partition-list -S apple-tool:,apple: -s -k "$KCPW" "$KC" >/dev/null
unset KCPW
echo "Pronto. Identidade criada:"
security find-identity -p codesigning | grep "$NAME"
