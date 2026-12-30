# Transações LETO com visibilidade e recuperação

## Estado atual

O cliente acumula operações até o commit. O servidor aplica o lote em
`leto_Transaction()` em `source/server/letofunc.c`. Em tabelas abertas
exclusivamente, sem autoincremento, o cliente pode determinar o número
físico e manter a imagem das inserções até o commit. Há navegação natural
e por tags de campo numérico, data ou lógico nas condições já suportadas
pelo índice transacional. Filtros e outras ordens são recusados durante
a navegação dessas inserções.

O mesmo suporte funciona em tabelas compartilhadas quando a aplicação
já mantém um `FLock()` sobre a tabela. O cliente consulta a contagem
física sob esse lock antes da primeira inserção. Nenhum lock de arquivo
adicional é adquirido automaticamente.

Com `Share_Tables=0`, o servidor reserva números de registros para uma
transação por tabela. Outros clientes podem ler os registros confirmados e
atualizar registros existentes sob os locks usuais. Uma inserção concorrente
na mesma tabela é recusada até o fim da reserva. O cliente não adquire
`FLock()` automaticamente nesse modo. A reserva exige uma tabela sem
autoincremento e um servidor com suporte ao protocolo. Com
`Share_Tables=1`, outros programas podem alterar o arquivo diretamente,
portanto a reserva não é oferecida e permanece o comportamento anterior.

O teste `tests/test_transaction_appends.prg` cobre aliases, memo, busca,
commit, rollback e reutilização da reserva. O teste de isolamento aceita
`--reservations` para verificar que outro cliente não consome a reserva.
O teste `tests/test_transaction_exclusive_appends.prg` cobre as inserções
exclusivas, memo, reposicionamento, busca, commit e rollback.
`tests/test_transaction_locked_appends.prg` cobre o caso com `FLock()`.
O teste de isolamento aceita `--file-lock` para verificar dois clientes.

O servidor atribui a mesma identidade aos aliases cujo nome de arquivo
resolvido é igual, inclusive com `No_Save_WA=0` e `Share_Tables=1`.
O estado de cada área permanece independente. A identidade vale enquanto
houver áreas abertas para esse nome no servidor. Caminhos diferentes que
apontem fisicamente ao mesmo arquivo, como links, não têm equivalência
garantida. A visibilidade continua limitada às ordens transacionais
suportadas.

Para verificar os dois modos após compilar o cliente e o servidor, execute
`python3 tests/run_transaction_alias_identity.py /caminho/letodb`.

O servidor valida referências e locks de registros existentes antes de
aplicar o lote. Antes de alterar um registro, guarda em memória os valores
dos campos envolvidos e o estado de exclusão. Em falhas retornadas pelo
RDD durante a aplicação ou o flush, tenta desfazer os comandos na ordem
inversa. Inserções já realizadas são marcadas como excluídas, sem truncar
o arquivo. Falhas no próprio desfazimento são registradas no log.

Sem o diário durável, esse desfazimento é limitado ao processo em execução.
Uma queda pode deixar alterações aplicadas. O modo descrito abaixo
adiciona recuperação física antes de aceitar conexões.

## Recuperação física no Linux e Windows

Configure `Share_Tables=0`, `No_Save_WA=1` e um `DataPath` absoluto
dedicado ao servidor. Inicie o servidor com `LETO_TX_RECOVERY=1`.
Os arquivos gerenciados não podem ser abertos ou alterados por outros
programas, UDFs ou acesso direto. No Linux, o modo requer um sistema de
arquivos local com `flock`, renomeação atômica e `fsync` de arquivos e
diretórios. No Windows, requer um volume NTFS local. O servidor mantém
um lock exclusivo no diretório no Linux e no arquivo reservado
`.letodb-tx-lock` no Windows. No Windows, o diretório deve permitir
criar esse arquivo, inclusive na inicialização sem recuperação.

O diário cobre transações dos RDDs DBFCDX e DBFNTX. Antes de aplicar o lote,
o servidor sincroniza cópias do DBF, memo e arquivos de índice abertos,
com verificações de integridade. Durante a aplicação, outras requisições
aguardam. As leituras normais continuam concorrentes fora dessa janela.
Após sincronizar os arquivos alterados, o servidor publica a decisão de
commit por renomeação do diário. Uma queda antes dessa decisão faz o
servidor restaurar as cópias na próxima inicialização. A restauração pode
ser reiniciada após outra queda.

Se ocorrer uma falha de E/S após a publicação do diário, o servidor impede
novas operações e exige reinício para recuperação. Preserve os arquivos
`.letodb-tx-*` até concluir a recuperação. Se a integridade de uma cópia
falhar, a inicialização é recusada. Não desative o modo para contornar isso.
O cliente pode ficar sem confirmação se a conexão cair após o commit.

O custo inclui copiar os arquivos envolvidos a cada commit e serializar
os commits. Esse modo é opcional. No Windows, defina
`LETO_TX_RECOVERY=1` no ambiente do processo antes de iniciar o servidor.
Não há garantia de recuperação para tabelas compartilhadas externamente,
outros RDDs ou operações fora de uma transação LETO. Não se deve inferir
isolamento Read Committed completo para todas as formas de navegação CDX.
Para DBFNTX, abra todos os índices usados com `SET INDEX TO` em cada área.
Os testes de inserções pendentes validam chaves de campo numéricas, de data
e lógicas em NTX e CDX. Para chaves numéricas, cobrem busca exata e
aproximada, navegação nos dois sentidos, alteração de chave, commit e
rollback. Chaves de texto usam a comparação da página de código Harbour da área,
que deve coincidir com a página ativa do cliente. A comparação considera
tabelas de ordenação, acentos e dígrafos conforme o RDD. Os testes cobrem
PTISO, CS852 e UTF8EX, incluindo prefixos, escopos e navegação descendente.
O teste UTF8EX compara campos e expressões com a navegação do índice
confirmado, usando texto acentuado e caracteres japoneses.

Expressões locais podem combinar campos, literais, operadores aritméticos
e lógicos e funções determinísticas selecionadas, como `UPPER`, `DTOS`,
`ABS`, `INT`, `LEFT` e `IIF`. Filtros e escopos também participam da
navegação. O teste cobre concatenação e expressões numéricas aninhadas.

Funções de usuário podem ser habilitadas explicitamente no cliente com
`Leto_TransKeyFunction("MINHACHAVE")`. A função deve estar vinculada ao
cliente e ao servidor, com a mesma implementação e configuração. Ela
precisa ser determinística, sem efeitos colaterais e depender apenas dos
argumentos. O retorno da função de registro é lógico. Para revogar, use
`Leto_TransKeyFunction("MINHACHAVE", .F.)`. O registro vale para o processo
do cliente. A equivalência do código e a pureza são responsabilidade da
aplicação e não são verificadas automaticamente.

Macros e referências a outras áreas permanecem sem suporte. Outras páginas
UTF-8 e comparadores personalizados precisam de testes próprios. Ordens
condicionais podem usar a expressão FOR quando ela passa pela mesma
validação de expressões determinísticas da chave. A condição é avaliada
na imagem pendente antes de incluir a chave na navegação. Ordens únicas,
customizadas, com WHILE ou com FOR não validável permanecem limitadas. Quando há
alterações pendentes, a navegação por uma ordem sem suporte gera erro
`EG_UNSUPPORTED` para evitar resultados incompletos. Não se deve
presumir isolamento completo nesses casos. Para executar as suítes com
páginas de código específicas, defina `LETO_TEST_PT=1`,
`LETO_TEST_CS=1` e `LETO_TEST_UTF8=1`. Use `LETO_TEST_NTX=1` para NTX.
A opção `LETO_TEST_UDF=1` vincula funções de teste ao cliente e ao servidor
descartáveis e verifica registro e revogação.

A proteção de manutenção registrada no servidor impede os comandos de
manutenção suportados enquanto clientes atualizados mantêm transações
abertas. Ela não fornece versões de registros nem recuperação de arquivos.

## Requisitos para a implementação

1. O servidor deve possuir a identidade e o estado de cada transação.
   Associar operações e locks à conexão e às tabelas, inclusive quando uma
   área é reaberta ou há mais de um alias para o mesmo arquivo.
2. Para inserções, reservar o número físico sob o controle do servidor e
   registrar a reserva antes de alterar o DBF. O escritor deve encontrar
   suas próprias inserções por número, navegação e índice. Os demais
   clientes devem enxergar EOF ao acessar diretamente uma reserva alheia.
   Rollback não pode truncar o DBF se outros usuários já anexaram registros.
3. Para atualizações, conservar a imagem confirmada e as chaves antigas
   enquanto houver alterações pendentes. Todas as formas de leitura,
   inclusive expressões, filtros, agregações e navegação CDX, devem aplicar
   a mesma regra de visibilidade. Tags condicionais, únicas e customizadas
   precisam de testes próprios.
4. Registrar no log durável as informações necessárias à recuperação antes
   de alterar DBF, memo ou índice. Registrar a decisão de commit e definir
   a ordem de sincronização do log e dos arquivos. A recuperação precisa
   ser idempotente, inclusive quando ocorre outra queda durante a recuperação.
   Não presumir que repetir uma operação RDD corrige uma página de índice
   parcialmente gravada. A estratégia de recuperação de índices e memos
   deve ser validada para cada formato suportado.
5. Coordenar a publicação da decisão entre todas as tabelas envolvidas.
   Leituras iniciadas após a publicação devem observar o estado confirmado.
   Reter os locks de escrita até a conclusão. Detectar resultado incerto
   quando a conexão cai durante o commit.
6. Executar recuperação exclusiva antes de aceitar conexões após uma
   falha. Definir como tratar arquivos ausentes, alterações externas,
   logs incompletos e falhas de E/S. Na dúvida, impedir a abertura dos
   arquivos afetados e preservar o log para diagnóstico.

## Validação necessária

O teste de inserções deve passar com múltiplas inserções, reposicionamento,
memórias de campo memo, aliases e rollback. Testar também leitores
independentes, chaves alteradas, índices únicos, múltiplas tabelas e
desconexão durante cada fase. Para recuperação, interromper um servidor
descartável em pontos controlados de escrita, sincronização, publicação
e recuperação. Verificar DBF, memo e todas as tags após cada reinício.

A matriz de recuperação cobre os formatos DBFCDX e DBFNTX com memos
FPT, DBT e SMT nas combinações suportadas. A recuperação física exige
acesso exclusivo pelo servidor com `Share_Tables=0` e `No_Save_WA=1`.
Escritores externos e acesso compartilhado direto ficam fora dessa garantia.

O teste de aceitação Linux `tests/run_transaction_crash.py` agora simula
quedas durante a aplicação e durante a recuperação, reiniciando o servidor
sobre o mesmo DataPath temporário. Após compilar `rddleto.hbp`, execute
`python3 tests/run_transaction_crash.py`. O teste verifica DBF, memo e CDX.
No Windows, execute `python tests/run_transaction_crash_windows.py`
em NTFS local após compilar `rddleto.hbp`. O teste também verifica
interrupção da recuperação e concorrência entre clientes.

Para validar SMT, defina `LETO_TEST_SMT=1`. Para validar DBFNTX/DBT,
defina `LETO_TEST_NTX=1` no ambiente do teste
de recuperação Linux ou Windows. O teste verifica os arquivos criados,
a recuperação após falhas e os dados e índices após um commit.

No Linux, `python3 tests/run_transaction_access_modes.py` verifica a recusa
de configurações incompatíveis e a exclusão entre instâncias sobre o mesmo
diretório. O teste usa apenas servidores e diretórios temporários.

Para executar a matriz Windows completa, gere o arquivo temporário no
Linux ou Windows com `python3 tests/prepare_transaction_matrix.py` e execute
`tests/Executar-TransactionMatrix-Windows.ps1` no Windows. São necessários
Python, Harbour/hbmk2, Zig e OpenSSL em `C:\msys64\clang64`.
O script usa diretórios e certificados temporários e monitora CPU e memória.
O relatório fica em `tests/TransactionMatrix-Windows-report.txt`.

No Linux, execute o teste quatro vezes, com as combinações das variáveis
`LETO_TEST_NTX` e `LETO_TEST_SMT` desativadas ou iguais a 1.
As combinações são CDX/FPT, NTX/DBT, CDX/SMT e NTX/SMT.
O teste interrompe a aplicação e a recuperação em pontos controlados.
O processo de teste requer uma biblioteca `rddleto` compilada com TLS.

O teste `python3 tests/run_sql_join_crash.py` valida o cursor
`SELECT ... JOIN ... FOR UPDATE` em Linux com TLS e
`LETO_TX_RECOVERY=1`. Ele compila um servidor instrumentado em diretório
temporário, interrompe a aplicação após o primeiro e o segundo registro
e verifica DBF, memo e índices após cada reinício. Também verifica um
commit concluído após reinício. Requer `rddleto.hbp` compilado e OpenSSL.
A injeção de falha existe apenas na cópia temporária do servidor.

No Windows, execute `tests/Executar-SQLJoin-Recovery-Windows.ps1`.
O script compila com Zig e OpenSSL, usa uma cópia temporária em NTFS
e executa a mesma validação de JOIN sobre TLS. Requer Python 3,
`hbmk2` e OpenSSL disponíveis na máquina.

## Acesso direto por aplicações externas

Com `Share_Tables=1`, o servidor utiliza os bloqueios do RDD. O esquema
configurado em `LOCK_SCHEME` precisa corresponder ao usado pela aplicação
que abre os arquivos diretamente. Consulte `dbInfo(DBI_LOCKSCHEME)` na
área local e confira o esquema efetivo no servidor. O protocolo também deve
ser validado para o RDD e sistema operacional utilizados.

O teste `python3 tests/run_external_lock_compat.py` usa arquivos temporários
e compara os esquemas DBFCDX 3, 4 e 5 nos dois sentidos, com bloqueios de
registro e arquivo. No Linux e no Windows 10, esquemas iguais bloquearam
o mesmo registro e o arquivo conforme esperado. Esquemas diferentes
permitiram bloqueios simultâneos sobre o mesmo registro. O teste exige
`hbmk2`, o servidor compilado e a biblioteca `rddleto`.

Esses resultados não garantem isolamento ou recuperação transacional
com escritores externos. A recuperação física exige `Share_Tables=0`,
`No_Save_WA=1` e uso exclusivo pelo servidor. Para validar outra aplicação,
é necessário identificar seu RDD, esquema de bloqueio e acesso aos arquivos
DBF, memo e índices, além de testar suas operações reais.

## CDX order guard validation

The pending-append test covers conditional CDX navigation and changes to
FOR membership. Custom CDX orders can use the server's existing manual
keys during buffered updates when there is no FOR/WHILE expression,
filter, unique flag or SET DELETED filtering. Pending appends do not
create manual keys. Unique field orders also support navigation when
the field has not been updated. Up to 64 affected records can be merged
when their visible keys are distinct and server seeks confirm that
no other indexed record owns each new key. Conditional unique field
orders also reevaluate FOR membership. Records outside the condition
do not participate in collision checks. Key swaps, collisions and
larger affected sets remain guarded. No appends, filters,
WHILE expressions or SET DELETED are allowed for this merge.
The server index can also be used when neither the key nor any field in
the validated FOR expression has changed. Stable unique key expressions validated by the
transaction expression parser when all referenced fields remain unchanged.
The first 64 fields are tracked. Other unique and custom orders remain guarded.

Custom key additions and deletions are also rejected while a transaction
is active. These operations currently go directly to the server and cannot
be rolled back with the buffered record updates. Changes to the custom
or unique order flags are also rejected during a transaction.

## Windows recovery ownership validation

Seven isolated NTFS scenarios passed with TLS. The test verifies rejection
of incompatible settings and conflicting server ownership, then checks that
recovery can start after the previous owner releases the directory.
The Windows run sampled a peak guest CPU of 43% and at least 3357 MiB of
free guest memory.

Prepare the archive with `python3 tests/prepare_transaction_matrix.py`,
then run `tests/Executar-TransactionAccess-Windows.ps1` in PowerShell.
The script builds with Zig, uses temporary directories, and monitors
guest CPU and memory. Results are written to
`tests/TransactionAccess-Windows-report.txt`.
