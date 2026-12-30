# Transporte TLS do LetoDBf

As compilações pelos arquivos `.hbp` usam TLS 1.3 com
ChaCha20-Poly1305 por padrão. É necessário instalar os cabeçalhos e as
bibliotecas do OpenSSL 3.5 ou superior. O OpenSSL 3.5 LTS é a versão
mínima suportada neste fork. Versões anteriores geram erro de compilação.
Use headers e bibliotecas da mesma instalação e arquitetura.
No Windows, builds TLS com MinGW GCC exigem GCC 14 ou superior.
O requisito de GCC não se aplica ao Clang nem ao MSVC.
Ao vincular uma aplicação à biblioteca estática
RDD/C API, inclua também `ssl` e `crypto` nas bibliotecas do projeto.

## Configuração

No servidor, configure as variáveis de ambiente antes de iniciar o processo.

```bash
export LETO_TLS_CERT=/caminho/servidor-chain.pem
export LETO_TLS_KEY=/caminho/servidor-key.pem
```

O certificado deve corresponder ao nome DNS ou endereço IP utilizado
pelos clientes, por meio da extensão Subject Alternative Name. Proteja
a chave privada com permissões restritas.

No serviço Windows, os arquivos são encontrados automaticamente a partir
do executável. Se ele estiver em `bin`, a pasta `certs` fica na raiz da
instalação. Caso contrário, `certs` fica ao lado do executável.

- `certs/servidor.pem` ou, na ausência dele, `certs/server.pem`
- `certs/server-key.pem`

O serviço precisa de acesso de leitura aos arquivos. Com o serviço instalado
para início automático, a configuração permanece válida após reiniciar o
Windows. Não é necessário configurar o registro para os caminhos TLS.

No cliente, a cadeia de confiança do OpenSSL é usada por padrão. Para
uma autoridade certificadora privada, configure o arquivo PEM.

```bash
export LETO_TLS_CA=/caminho/ca.pem
```

No Windows, os projetos também vinculam `crypt32` e `bcrypt`.
O OpenSSL usa essas bibliotecas para acessar certificados do sistema e
gerar números aleatórios, respectivamente. O arquivo `letodb.hbc`
passa `ssl`, `crypto`, `crypt32` e `bcrypt` às aplicações Harbour que usam o
RDD. Configure as mesmas variáveis no ambiente do processo ou do serviço. A instalação do OpenSSL deve disponibilizar a cadeia de
confiança ou o arquivo indicado em `LETO_TLS_CA`. Os comandos de
administração do servidor também precisam confiar no certificado e
usar um endereço presente nele.

No Windows com Zig, os projetos `letodbsvc.hbp`, `letodb.hbp` e
`rddleto.hbp` usam `LETO_OPENSSL_ROOT` quando definida. Caso contrário,
derivam a raiz de `HB_WITH_OPENSSL`, que deve apontar para `include`.
Sem essas variáveis, usam `C:/msys64/clang64`. Para outras instalações,
configure a raiz
antes de compilar. Exemplo no CMD, usando uma instalação x86:

```bat
set "LETO_OPENSSL_ROOT=C:\OpenSSL-Win32"
hbmk2 letodbsvc.hbp -rebuild
hbmk2 letodb.hbp -rebuild
hbmk2 rddleto.hbp -rebuild
```

A raiz deve conter `include/openssl` e `lib` com as bibliotecas
compatíveis com o compilador e a arquitetura escolhidos.

Em builds MinGW de 32 bits, informe tanto o diretório de headers quanto o de
bibliotecas da mesma instalação OpenSSL x86 ao compilar o RDD e a aplicação:

```sh
hbmk2 rddleto.hbp -I<CAMINHO_OPENSSL_X86>/include -L<CAMINHO_OPENSSL_X86>/lib -rebuild
hbmk2 aplicacao.hbp -I<CAMINHO_OPENSSL_X86>/include -L<CAMINHO_OPENSSL_X86>/lib -rebuild
```

`-I` escolhe os headers, mas não escolhe a biblioteca usada no link. Se os
headers e as bibliotecas vierem de versões ou arquiteturas diferentes, o
arquivo estático do RDD pode ser criado, mas o link final falha em símbolos
OpenSSL, como `SSL_SESSION_get_time_ex`.

Não há fallback automático. Certificados inválidos, nomes incorretos
e ausência de chave ou certificado no servidor impedem a conexão.

Os contextos TLS são reutilizados quando os caminhos e os metadados dos
arquivos de certificado, chave ou CA permanecem iguais. Alterações
invalidam o contexto para novas conexões. Conexões existentes continuam
usando a sessão já estabelecida. A cadeia de confiança padrão do sistema
é carregada a cada conexão quando `LETO_TLS_CA` não está definido.

A retomada TLS 1.3 usa tickets em memória, com até 16 endpoints por
processo cliente. O servidor emite dois tickets por sessão. Antes de
oferecer um ticket, o cliente verifica novamente a cadeia e o nome do
servidor com a confiança atual. Se a retomada não estiver disponível,
a conexão faz um handshake completo. Não há envio de dados 0-RTT.

Para desativar a retomada, configure `LETO_TLS_RESUMPTION=0` no processo
cliente ou servidor antes de iniciá-lo. Os tickets não são gravados em disco.

## Compatibilidade

Para conectar a uma instalação antiga, configure explicitamente
`LETO_TRANSPORT=legacy` nos processos que devem usar o protocolo antigo.
Esse modo permite comunicação sem TLS. A proteção do transporte legado
depende da configuração de criptografia antiga, incluindo
`Crypt_Traffic`. Use apenas durante a migração.

TLS protege toda a conexão principal. No protocolo TLS atualizado, o
desafio inicial e as senhas de login e administração seguem dentro do
túnel autenticado, sem cifragem Blowfish adicional. A parada utiliza
um token vinculado à sessão TLS. O protocolo legado continua disponível
somente quando selecionado explicitamente.

Cliente e servidor TLS precisam anunciar o protocolo TLS. A versão nova
recusa servidores TLS que não anunciem esse protocolo. Quando ambos
anunciam SCRAM, o login usa SCRAM-SHA-256 dentro do túnel. Clientes TLS
anteriores continuam usando a senha dentro do túnel para compatibilidade.

## Contas e migração

Compilações com TLS armazenam verificadores SCRAM-SHA-256 com salt
aleatório e 4.096 iterações de PBKDF2. O formato do verificador segue
o formato textual do PostgreSQL. A senha é usada como sequência de
bytes, sem SASLprep. O protocolo de mensagens é próprio do LetoDBf.

Ao abrir um arquivo antigo, o servidor converte os verificadores em
memória. O arquivo é gravado no novo formato na próxima alteração de
conta ou ao executar `Leto_UserFlush()` com acesso administrativo.
Antes da primeira substituição, uma cópia do arquivo antigo é criada
com o sufixo `.pre-scram`. Se a conversão ou a cópia falhar, a gravação
é recusada. Preserve essa cópia em local protegido.

O arquivo novo começa com `LETO-SCRAM-1` e contém nomes, permissões e
verificadores. Proteja o arquivo e seu diretório contra acesso indevido.
Em Unix, o arquivo novo é criado com permissão 0600. No Windows, restrinja
a ACL do diretório. Versões antigas do servidor não leem o formato novo.
Para voltar, pare o servidor e restaure a cópia anterior, considerando
que alterações posteriores de contas serão perdidas. Faça backup antes
de atualizar e teste a migração em uma cópia dos dados.

A compactação LZ4 continua disponível. A conexão auxiliar legada de
erros e verificação de processo não é utilizada no modo TLS.

## Verificação

Compile `tests/test_tls_transport.prg` com a biblioteca RDD TLS e as
bibliotecas OpenSSL. Execute contra um servidor de testes com o CA
configurado. O teste cria uma tabela temporária, grava e lê campos memo
grandes e remove a tabela após sucesso. Com o argumento `reject`, verifica
que a conexão é recusada.

```bash
hbmk2 tests/test_tls_transport.prg -L<caminho-da-lib> -lrddleto -lssl -lcrypto
./test_tls_transport servidor:2812
./test_tls_transport servidor:2812 zip
./test_tls_transport servidor:2812 reject
```

Para o segundo comando, retire a configuração de confiança de uma CA
privada ou use um certificado cujo nome não corresponda ao servidor.
Execute os testes com uma base descartável.


O teste criptográfico independente pode ser executado com

```bash
cc -DLETO_TLS=1 -Iinclude source/common/letoscram.c tests/test_scram.c -lcrypto -o /tmp/test-scram
/tmp/test-scram
```

O teste de login em `tests/test_tls_auth.prg` cobre senha válida e
inválida. Use apenas um servidor de teste e um arquivo de contas
descartável.

## Medição de retomada e registros

No Linux, compile a sonda de transporte com os cabeçalhos do Harbour.
Substitua o caminho de inclusão conforme a instalação.

```bash
cc -DLETO_TLS=1 -DUSE_LZ4=1 -Iinclude -I/caminho/harbour/include \
  source/common/letotls.c source/common/letoline.c tests/test_tls_resumption.c -lssl -lcrypto -o /tmp/test-tickets
python3 tests/run_tls_resumption.py /tmp/test-tickets --server /caminho/letodb --bench
```

O teste cria um servidor e certificados temporários. Verifica a retomada,
a rejeição de uma CA diferente e de um nome incorreto. A medição inclui
conexão TCP, handshake e primeira resposta, sem login da aplicação.

Para medir os registros de operações reais, compile a sonda com a
biblioteca RDD e execute em um servidor de teste sem exigência de login.

```bash
hbmk2 tests/test_tls_browse.prg tests/tls_record_probe.c -mt -Iinclude \
  -L/caminho/da/lib -lrddleto -lssl -lcrypto
./test_tls_browse 127.0.0.1:2812
```

Os tamanhos incluem o cabeçalho TLS de 5 bytes e a sobrecarga da cifra,
sem os cabeçalhos TCP/IP. A sonda é exclusiva de testes de uma thread.

Em um teste Linux local, 100 buscas produziram 100 registros de entrada
de 44 a 46 bytes e 100 de saída de 46 bytes. Os 99 `DBSkip()` produziram
10 registros em cada direção, com pré-busca. A mediana de 51 conexões
ao servidor foi 20,374 ms sem retomada e 20,247 ms com retomada.
Esse ensaio não demonstrou ganho relevante no tempo total local.
Em um par TLS independente, as medianas foram 3,478 ms e 1,483 ms.

No mesmo equipamento, o `openssl speed -aead` mediu AES-128-GCM e
ChaCha20-Poly1305 em 865 e 896 MB/s para 1 KiB, respectivamente.
Para 16 KiB, foram 1.308 e 960 MB/s. São resultados de cifra isolada.
ChaCha20-Poly1305 permanece como cifra padrão.
