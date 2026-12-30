# Escopo do Enlace

O que o projeto se propõe a fazer, o que já entrega e o que fica de fora. O detalhe de cada versão está
no [roadmap](../ROADMAP.md).

## Objetivo

Uma linguagem interpretada, com tipos conferidos antes da execução e em português, para regras de
negócio, automação e aplicações profissionais.

Três diferenciais decidem as prioridades:

1. Programação empresarial em português.
2. Segurança e previsibilidade.
3. Integração com sistemas que já existem.

## Dentro do escopo

| Área | Hoje | Ainda falta |
|---|---|---|
| Linguagem | Tipos, `Opcional`, `Resultado`, closures, métodos, módulos, exceções, genéricos conferidos, interfaces, valores fixos, módulos isolados | – |
| Números | Inteiro de 32 e 64 bits com limite conferido, decimal exato, datas | Hora e fuso junto com a data |
| Memória | Contagem de referências, procura de círculos e limite escolhido por quem executa | – |
| Concorrência | Tarefas cooperativas com resultado, espera, cancelamento e erro tratável | Uso de vários núcleos, limpeza garantida ao cancelar |
| Segurança | Checagem antes de executar, limites de memória e de tempo, permissões por pasta | – |
| Biblioteca | Texto, matemática, listas, arquivos de texto | Mapas, datas, JSON, rede e bancos de dados |
| Integração | API em C, com exemplos em C, Python e Lazarus | Uma regra chamar funções do sistema |
| Ferramentas | Verificador, análise para editores, formatador e extensão do VS Code | Erros e sugestões no editor, Enlace Studio e depurador |
| Sistemas | Windows x64; Linux e macOS em x64 e ARM64 | – |

"Ainda falta" é compromisso de direção, não de data.

## Fora do escopo

- **Compilar para binário nativo.** O mesmo arquivo `.enlace` roda onde houver o interpretador.
- **Herança de implementação.** Interfaces e composição atendem aos mesmos casos.
- **Regras da linguagem reescritas nas ferramentas.** A fonte é sempre o interpretador.
- **Dependências no interpretador** além da biblioteca padrão do C.
- **Telemetria ou envio de código do usuário** para serviços externos.

## Não prometido ainda

- Suporte ao Delphi: fica para o futuro, sem versão marcada (D67).
- Sintaxe estável: só a partir da v1.0.
- Uso em produção: o cálculo já é exato, mas a linguagem ainda muda entre versões.
- Isolamento de programas hostis só com o interpretador: as permissões e os limites reduzem o risco, e o isolamento é do sistema operacional.
