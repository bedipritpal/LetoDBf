# Regras do Projeto LetoDBf

## Objetivo de Economia
- use rg no lugar do grep
- Nunca varra o repositório inteiro recursivamente (`find .` ou `grep -rn .` sem filtro). Busque apenas nas pastas relevantes listadas abaixo.
- Seja direto e evite ler arquivos grandes por completo quando puder buscar linhas específicas.

## Estrutura de Pastas
- `source/client/` - Código-fonte do cliente (Harbour/C)
- `source/server/` - Código-fonte do servidor
- `include/` - Arquivos de cabeçalho (.h / .ch)
- `tests/` - Exemplos e testes

## Como Compilar e Testar
- Use `hbmk2` com os arquivos `.hbp` da raiz para compilar.
- Logs de build costumam ficar em `/tmp/` (ex: `/tmp/hdroid-get-release-build.log`).

## Nomes de variáveis Harbour/xBase
- Use prefixos de tipo e nomes descritivos nas novas variáveis.
- `cVar` para texto, `dVar` para data, `lVar` para lógico e `nVar` para número.
- `tVar` ou `dtVar` para timestamp.
- `aVar` para array, `hVar` para hash, `oVar` para objeto e `bVar` para codeblock.
- Use `xVar` para valores de tipo variável ou desconhecido.
- Ao alterar código existente, siga a convenção nas variáveis novas e evite renomeações sem relação com a tarefa.

