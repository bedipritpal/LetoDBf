# Validação em Windows nativo

Em 23/12/2026, os binários Windows x64 do LetoDBf `5a26a4e`, compilados
com Harbour `aa07904`, passaram na VM Windows 10 x64. O iniciador exigiu
uma unidade NTFS para os dados temporários.

| Verificação | Resultado |
| --- | --- |
| Moeda (`Y`) em DBF e VFP | Passou |
| Conexão perdida e erro 1000 | Passou |
| Abertura de tabelas e índices | Passou |
| Inserções transacionais e collation | Passou |
| Dois clientes em isolamento normal, com locks e reservas | Passou |
| Desconexão do dono da transação | Passou |
| Recuperação após quedas injetadas nas posições 1 e 4 | Passou |
| Commit após recuperação | Passou |

Os clientes de isolamento foram executados na mesma VM. Os códigos `3` de
`crash-write-1` e `crash-write-4` correspondem à interrupção esperada pelo
servidor de teste, que encerrou com código `86`.

Consulte o [resultado geral](validacao-windows-nativo-20261223-162334/resultado.txt)
e os [logs](validacao-windows-nativo-20261223-162334/). A execução do serviço
Windows pelo gerenciador de serviços e testes entre máquinas distintas
permanecem fora desta validação.
