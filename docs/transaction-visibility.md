# Visibilidade transacional no LetoDBf

## Estado atual

O cliente acumula comandos no buffer transacional. As alterações são
identificadas pelo handle da área no servidor e pelo número do registro.
Ao reler um registro na mesma área, o cliente reaplica as alterações
pendentes. Uma segunda área aberta para o mesmo DBF tem outro handle.
O servidor cria os registros adicionados quando recebe o commit.

O teste `tests/test_transaction_visibility.prg` reproduz esses casos com
`DbAppend()`, `RLock()`, `DbCommit()` e as funções LETO existentes.
Foi executado em Linux com um servidor temporário e um DBF artificial.
As verificações de visibilidade retornaram negativo e o rollback
preservou o registro original.

## Proposta de implementação separada

Manter a sintaxe Harbour existente, incluindo seleção de área por alias,
`DbSeek()`, `DbSkip()`, `RecNo()`, `RLock()` e as funções LETO de transação.
Não habilitar o novo comportamento em produção antes dos testes abaixo.

1. Negociar uma capacidade de protocolo entre cliente e servidor. Manter
   o protocolo atual para pares antigos e recusar explicitamente recursos
   indisponíveis. Não deduzir identidade de tabela pelo texto do caminho.
   O servidor deve fornecer uma identidade de tabela válida na sessão,
   considerando a resolução real de arquivos e a política de compartilhamento.
2. Manter um estado transacional por conexão e tabela, com operações ordenadas
   por registro, incluindo alterações, exclusões, recalls e memos. Áreas
   abertas para a mesma tabela consultam esse estado. A identidade e o
   esquema devem ser validados antes de compartilhar alterações.
3. Definir a identidade de inserções ainda não confirmadas. O protocolo
   atual só conhece o número físico no commit. É necessário especificar
   o comportamento de `RecNo()`, `LastRec()`, `DbGoto()`, locks e a
   conversão para números físicos. Reservas físicas podem expor registros
   a outros clientes ou processos externos. Identidades virtuais exigem
   suporte explícito em toda a navegação. Avaliar essas opções com os
   comportamentos reais do Sciweb antes de escolher.
4. Integrar a visão transacional à navegação e aos índices CDX. Seek,
   ordenação, duplicatas, filtros, escopos e alterações de chave devem
   refletir a mesma visão. Cobrir também memos, exclusão e recall.
   Uma consulta SQL deve usar essa mesma visão das áreas RDD.
5. Definir concorrência, duração dos locks e falhas de commit. O servidor
   atual aplica operações em sequência. Não assumir atomicidade em caso
   de erro ou queda. Definir validação, recuperação e resultado desconhecido
   após perda de conexão antes de anunciar garantias adicionais.
6. Validar em bancos descartáveis com duas áreas e dois clientes, incluindo
   concorrência, rollback, falhas de rede, índices, memos e clientes antigos.
   Executar fluxos representativos do Sciweb sem mudar seu código Harbour.
   Validar Linux e Windows antes da liberação.

## Primeira etapa implementada

O servidor fornece uma identidade opaca para cada globo de tabela aberto.
O cliente consulta a capacidade antes de pedir a identidade. Servidores
antigos retornam NIL sem receber o comando privado. A função de diagnóstico
`leto_TableIdentity()` usa a área selecionada. A identidade é válida
somente enquanto o globo permanecer aberto no mesmo servidor. Não deve
ser persistida nem comparada entre servidores.

Esta etapa identifica globos segundo as regras de compartilhamento do
servidor. Ainda é necessário validar caminhos alternativos e links físicos
antes de tratar a identidade como identidade universal do arquivo.
O buffer transacional e a navegação permanecem inalterados. A identidade
ainda não fornece visibilidade de alterações entre áreas nem de inserções.

O teste `tests/test_table_identity.prg` verifica duas áreas da mesma
tabela e uma tabela distinta. Com `--legacy`, verifica o fallback
para NIL e a continuidade das operações RDD com um servidor antigo.
Execute com a porta e `--disposable` em um servidor local descartável.

## Atualização de registros existentes

O cliente agora associa os registros pendentes à identidade da tabela.
Leituras de campos e exclusão em aliases da mesma tabela reaplicam as
alterações pendentes. No encerramento da transação, os buffers das áreas
posicionadas em tabelas alteradas são invalidados para nova leitura.
O SQL evita buscas por CDX durante transações, pois as chaves pendentes
ainda não estão no índice do servidor.

Para tags CDX de campo numérico, data ou lógico, sem condição, escopo, filtro,
unicidade ou modo customizado, buscas exatas e aproximadas, `dbSkip()`, `dbGoTop()`
e `dbGoBottom()` consideram as chaves de registros existentes alteradas
na transação. A navegação combina o índice do servidor com os registros
alterados e considera a ordem das duplicatas. Tags de outros tipos
continuam sujeitas às limitações do índice do servidor.
Os locks continuam sujeitos às regras do servidor por área. O cliente
antigo mantém o comportamento anterior quando não há identidade disponível.
Inserções continuam invisíveis antes do commit. O SQL recusa consultar
uma tabela com inserções pendentes identificáveis para evitar resultados
incompletos. Esta etapa não oferece isolamento Read Committed completo.

O teste `tests/test_transaction_aliases.prg` cobre leitura de aliases já
posicionados, SQL, alteração de chave, commit, rollback e a proteção para
inserções pendentes. Verifica também buscas exatas e aproximadas numéricas,
tags de data e lógico, duplicatas,
navegação bidirecional, limites e ordem descendente. Execute apenas em servidor descartável, com a porta
e `--disposable`.

## Teste de caracterização

Compile com `hbmk2 tests/test_transaction_visibility.prg -mt -iinclude -Llib -lrddleto`.
Execute somente contra um servidor local descartável, passando a porta e
`--disposable`. O teste cria e remove `txvis_test.dbf` e seu índice.
O argumento adicional `--require-visibility` faz o teste falhar quando
alguma das verificações de visibilidade ainda não for atendida.

## Isolamento entre clientes

`tests/test_transaction_isolation.prg` executa como escritor e leitor em
processos independentes. O leitor verifica os valores e as buscas por índice
antes do commit, após o commit e durante e após um rollback. A tabela
`txisolation_test.dbf` e seu índice são criados no servidor descartável.

Compile com `hbmk2 tests/test_transaction_isolation.prg -mt -iinclude -Llib -lrddleto -o/tmp/letodb-tx-isolation`.
Execute com `python3 tests/run_transaction_isolation.py /tmp/letodb-tx-isolation PORTA --disposable`
em um servidor local descartável. O teste verifica a ausência de alterações
pendentes para outro cliente. Ele não comprova a navegação do próprio
escritor sobre inserções pendentes nem a recuperação após queda.

## Aninhamento e manutenção

Cada `leto_BeginTransaction()` na mesma conexão e pilha Harbour aumenta
o nível de aninhamento. Um commit interno reduz o nível sem enviar as
alterações ao servidor. O commit externo confirma o buffer. Um rollback
em qualquer nível cancela toda a transação. Não há savepoints.

Durante a transação, o RDD LETO rejeita `PACK`, `ZAP`, reindexação e
exclusão de tags com subcódigo 1031.

Clientes e servidores atualizados também registram a transação no servidor.
Enquanto houver uma transação registrada, o servidor rejeita esses comandos
de manutenção de outras conexões. A proteção é global e inclui tabelas não
envolvidas. O registro é removido ao finalizar a transação ou desconectar.
Clientes antigos não registram transações e não recebem essa garantia.
Operações diretas por UDF ou acesso externo aos arquivos exigem controles
adicionais.

O teste `tests/test_transaction_rules.prg` cobre aninhamento, rollback
e essas operações. Compile com `hbmk2 tests/test_transaction_rules.prg -mt -iinclude -Llib -lrddleto -o/tmp/letodb-tx-rules`
e execute com a porta do servidor descartável e `--disposable`.

O teste de isolamento também verifica a rejeição de exclusão de tag por
outra conexão. Para testar a liberação após queda do cliente, compile
`tests/test_transaction_guard_disconnect.prg` e execute com
`python3 tests/run_transaction_guard_disconnect.py EXECUTAVEL PORTA --disposable`.
Essa liberação não recupera alterações físicas de uma transação interrompida.
