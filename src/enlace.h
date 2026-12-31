/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* ENLACE — interpretador de referência em C11, sem dependências além da libc.

   Tipos e funções que as partes do interpretador dividem entre si. Outros programas usam enlace_api.h,
   implementado em api.c. O caminho de um programa, na ordem:

     instancia.c -> lexador.c -> parser.c (com modulos.c) -> checador.c -> avaliador.c (em tarefas.c)

   base.c, permissoes.c, valores.c, ciclos.c e biblioteca.c servem às outras. O mapa está em projeto/ARQUITETURA.md. */
#ifndef ENLACE_H
#define ENLACE_H

/* -std=c11 esconde clock_gettime e alloca nos cabeçalhos da glibc. Precisa vir antes de
   qualquer #include. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#endif

#define ENLACE_VERSAO "0.12.0"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <setjmp.h>
#include <math.h>
#include <time.h>
#include <stdint.h>
#include <stddef.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h> /* CommandLineToArgvW */
#include <malloc.h>   /* alloca */
#else
#include <alloca.h>
#endif

/* Como cada tarefa ganha sua própria pilha C (ver tarefas.c):
   fiber no Windows; troca de pilha própria em x86-64 e ARM64; nos demais processadores, uma
   thread POSIX por tarefa, com uma só rodando por vez. A última pode ser forçada com
   -DENLACE_TAREFAS_PTHREAD, que é como o CI a testa. */
#if defined(_WIN32)
#define TAREFAS_FIBER 1
#elif (defined(__x86_64__) || defined(__aarch64__)) && !defined(ENLACE_TAREFAS_PTHREAD)
#define TAREFAS_ASM 1
#else
#define TAREFAS_PTHREAD 1
#include <pthread.h>
#endif

/* No Windows de 64 bits, longjmp desfaz a pilha quadro a quadro, como numa exceção de C++, e isso
   derruba o programa de vez em quando em código otimizado. Sem o endereço do quadro, ele só restaura
   os registradores, como nos outros sistemas. */
#if defined(_WIN64) && defined(__x86_64__)
#undef setjmp
#define setjmp(buf) _setjmp((buf), NULL)
#endif

typedef struct Enlace Enlace;   /* uma instância do interpretador, definida abaixo */

/* o que fazer com o programa: executar, só conferir (--verificar) ou conferir e listar os nomes (--analisar);
   DESCREVER não usa programa nenhum; CONFERIR_FORMATO só diz se FORMATAR mudaria o arquivo */
typedef enum { EXECUTAR, VERIFICAR_TEXTO, VERIFICAR_JSON, ANALISAR, DESCREVER, FORMATAR, CONFERIR_FORMATO } Modo;

/* Todo bloco de memória de uma instância fica numa lista, para ser devolvido quando ela termina: um
   erro fatal abandona a leitura ou a execução no meio, e ciclos de referência nunca são soltos. */
/* O que o programa pode gastar, 0 = sem limite, que arquivos pode abrir e o que recebe de quem o executa. Vale para a instância inteira, e só
   ao executar. */
typedef struct {
    uint64_t memoria_mb, segundos;
    int restrito;                      /* 1 = só abre o que está nas pastas abaixo; 0 = abre tudo que o usuário abre */
    const char **ler, **gravar; int n_ler, n_gravar;
    char **argumentos; int n_argumentos;   /* para argumentos() */
    FILE *entrada;                     /* para ler_linha(); NULL, como na biblioteca = nada a ler */
} LimitesDeUso;
typedef enum { LER, GRAVAR, IMPORTAR } Acesso;
typedef struct { uint64_t disco, arquivo; } Identidade;      /* a que o sistema dá a uma pasta, seja qual for o nome dela */
typedef struct { char *caminho; Identidade id; } PastaAutorizada;   /* o caminho real */
typedef struct { PastaAutorizada *pastas; int n, cap; } Permissoes;   /* ver permissoes.c */
#define CODIGO_LIMITE 3                /* código de saída de quem passou de um deles */
#ifndef PASSOS_ENTRE_CONFERENCIAS     /* os testes olham a cada passo */
#define PASSOS_ENTRE_CONFERENCIAS 64   /* olhar o relógio custa quase o mesmo que uma instrução */
#endif

typedef struct Bloco { _Alignas(max_align_t) struct Bloco *ant; struct Bloco *prox; } Bloco;

/* Um trecho de uma linha do programa. Linhas contam de 1; colunas, de 0, em bytes; 'fim' fica depois do último. */
typedef struct { int linha, coluna, fim; } Lugar;

#define MAX_DIAGNOSTICOS 256
typedef struct { const char *codigo; int arquivo; Lugar onde; char *mensagem; } Diagnostico;

/* um nome declarado no programa, para --analisar (analise.c) */
typedef struct {
    const char *classe;        /* funcao, metodo, tipo, campo, parametro, variavel ou modulo */
    char *nome, *tipo;         /* tipo da variável, ou o que a função devolve; NULL = não se sabe */
    struct Tipo *visto;        /* o mesmo, durante a conferência: pode ficar mais preciso até o fim dela */
    int arquivo; Lugar onde;
    int simbolo_do_tipo;       /* o 'tipo' declarado no programa, se 'tipo' for o nome de um */
    int dono;                  /* de campo e método, o tipo; de parâmetro, a função */
    int ate;                   /* linha a partir da qual a variável não existe mais; 0 = vale no arquivo todo */
    int modulo;                /* arquivo que o apelido representa, ou -1 */
    int privado, opcional, variadico, fixo;
} Simbolo;
typedef struct { int simbolo, arquivo; Lugar onde; } Ocorrencia;
typedef struct { const char *caminho, *texto; size_t tam; char *real; } Aberto;   /* 'real' NULL: não é o texto de um arquivo */
/* 'importar "..." como nome', e o arquivo que ele representa, ou -1 se não pôde ser lido */
typedef struct { char *nome; int modulo, simbolo; } Apelido;
/* Um arquivo do programa; o principal é sempre o 0. Um módulo é reconhecido pelo caminho real, e lido uma vez só (D70). */
typedef struct {
    char *caminho;             /* como aparece em mensagens e em --analisar */
    char *real;                /* NULL no programa que veio de um texto: não é nenhum arquivo */
    int pronto;                /* um módulo que já foi lido até o fim */
    Apelido *apelidos; int n_apelidos, cap_apelidos;
    struct Node **decls; int n_decls;   /* de um módulo, o que está no topo dele, menos os métodos */
    char *relativo;            /* a partir da pasta do programa, para distinguir tipos de mesmo nome */
    char *endereco;            /* os apelidos que levam do programa a ele, calculados só quando a biblioteca pede; ver caminho_ate() */
    int sem_relativo;          /* esse caminho não existe: está em outra unidade, por exemplo. Vale o final que o distingue */
} Arquivo;
typedef struct { int de, para; Lugar onde; } Importacao;

#define TAM_NOME_TIPO 240
#define TEXTOS_DE_TIPO 6   /* uma mensagem cita no máximo cinco */

/* Todo o estado de uma instância. Não há variável global que mude: duas instâncias, na mesma thread
   uma depois da outra ou em threads diferentes ao mesmo tempo, nunca se encontram. */
typedef struct { struct Tarefa *ini, *fim; } Fila;

struct Enlace {
    Modo modo;
    FILE *saida, *erros;               /* NULL na biblioteca (api.c), que guarda os dois textos abaixo */
    char *texto_saida; size_t tam_saida, cap_saida;      /* da instância, e conta para o limite de memória */
    char *texto_erros; size_t tam_erros, cap_erros;      /* à parte: precisa servir quando a memória acabou */
    FILE *arquivo_aberto;              /* no máximo um por vez; ver abrir_arquivo() */
    Bloco blocos;                      /* cabeça da lista de blocos, que é circular */
    LimitesDeUso uso;
    int restrito; Permissoes pode[3];  /* por Acesso */
    size_t antes_do_bloco;             /* espaço antes de cada bloco, para o tamanho dele; 0 = sem limite de memória */
    uint64_t em_uso;                   /* bytes pedidos e ainda não soltos; só conta quando há limite de memória */
    int64_t passos;                    /* quantos faltam para olhar o relógio */
    uint64_t acaba_em;                 /* no relógio de relogio_ms() */
    int carregando;                    /* o programa ainda não começou: não há instrução a apontar */
    jmp_buf fim;                       /* onde encerrar() cai fora de uma tarefa */
    int codigo, encerrando;            /* código de saída; se uma tarefa pediu para encerrar */

    /* leitura do programa */
    Diagnostico diagnosticos[MAX_DIAGNOSTICOS]; int n_diagnosticos;
    Arquivo *arquivos; int n_arquivos, cap_arquivos;
    char *pasta_do_programa;           /* a pasta-base real; ver mostrar_caminho() */
    jmp_buf *retomada;                 /* onde a leitura continua depois de um erro; NULL = não continua */
    int arquivo_atual;                 /* arquivo em leitura ou da declaração em conferência */
    uintptr_t base_pilha_analise;
    char **generic_params_ativos; int n_generic_params_ativos, cap_generic_params_ativos;
    Importacao *importacoes; int n_importacoes, cap_importacoes, ha_ciclo;
    int *pilha_importacao; int n_pilha_importacao, cap_pilha_importacao;
    char **sombras; int n_sombras, cap_sombras;   /* variáveis locais que escondem uma função na renomeação */

    /* análise para editores */
    Simbolo *simbolos; int n_simbolos, cap_simbolos;
    Ocorrencia *ocorrencias; int n_ocorrencias, cap_ocorrencias;
    Aberto *abertos; int n_abertos, cap_abertos;
    int ha_erro_de_escrita;            /* o checador só resolve os nomes, sem acusar nada */

    /* declarações */
    struct Node **decls_tipos; int n_decls_tipos, cap_decls_tipos;
    struct Node **metodos_decls; int n_metodos_decls, cap_metodos_decls;
    struct Node **funcoes_decls; int n_funcoes_decls, cap_funcoes_decls;

    /* checador: a função cujo corpo está sendo conferido */
    struct Node *tipo_do_metodo;       /* o tipo dono do método em conferência: os parâmetros de tipo dele valem ali */
    struct Node *funcao_atual;         /* a função ou o método em conferência */
    struct Tipo *retorno_atual;        /* tipo de retorno declarado; NULL = nenhum */
    struct Tipo *tipo_devolvido;       /* o do último 'retornar' conferido */
    int em_tarefa;                     /* a expressão atual é a de um 'tarefa', que roda fora de qualquer função */
    int em_capturar;                   /* dentro de um bloco 'capturar' da função atual */
    int em_laco;                       /* quantos laços da função atual estão em volta */
    char texto_sugestao[300];          /* resultado de voce_quis_dizer() */
    char texto_porque[600];            /* resultado de porque() */
    char textos_tipo[TEXTOS_DE_TIPO][TAM_NOME_TIPO]; int vez_texto_tipo;   /* resultados de tipo_nome_legivel() e nome_mostrado() */

    /* execução */
    struct Tipo **limites; int n_limites, cap_limites;   /* ver limite_canonico() */
    struct Env *globais;
    struct Elo *mortos; int enterrando;   /* ver enterrar() */
    struct Elo *acompanhados;          /* o que pode formar um círculo, em uma lista circular; ver ciclos.c */
    uint64_t alocado, procurar_em;     /* bytes pedidos até hoje, e com quantos vem a próxima procura */
    int entrada_comecou, entrada_acabou;   /* ver ler_linha() */
    uint64_t estado_aleatorio;
    struct Tarefa *tarefa_atual;       /* NULL fora de uma tarefa */
    struct Tarefa *tarefas;            /* todas as que ainda não foram liberadas */
    Fila prontas;                      /* a próxima a rodar é a primeira */
    struct Registro *falhas, *ultima_falha;   /* que ninguém observou, na ordem em que ocorreram */
    int n_perdidas;                    /* dessas, quantas ninguém mais pode observar */
    void *ctx_escalonador;
    int escalonador_pronto;
#if defined(TAREFAS_FIBER)
    int converteu_thread;
#elif defined(TAREFAS_PTHREAD)
    pthread_mutex_t trava_vez;
    pthread_cond_t acorda_escalonador;
    struct Tarefa *vez;                /* NULL = escalonador */
#endif
};

/* garante espaço pra mais um item em 'v' (n usados, cap reservados) */
#define CRESCER(v, n, cap) \
    do { \
        if ((n) >= (cap)) { (cap) = (cap) ? (cap) * 2 : 16; (v) = xrealloc(en, (v), (size_t)(cap) * sizeof *(v)); } \
    } while (0)

/* Parser, renomeação de módulos e checador são recursivos e rodam na pilha do processo (a
   menor é a do Windows, 2 MB). Código aninhado demais vira erro claro antes de estourá-la. */
#define PILHA_ANALISE (700 * 1024)
/* Endereço do quadro atual na pilha C. Não serve o de uma variável local: o AddressSanitizer pode
   mover as variáveis para fora da pilha. */
#define AQUI_NA_PILHA ((uintptr_t)__builtin_frame_address(0))

/* ---------------- tokens ---------------- */

typedef enum {
    T_INDENT, T_DEDENT, T_NEWLINE, T_EOF,
    T_IDENT, T_INT, T_DEC, T_STR,
    /* palavras-chave */
    T_FUNC, T_VAR, T_TIPO, T_SE, T_SENAO, T_SENAOSE,
    T_COMBINAR, T_CASO, T_RETORNAR, T_ENQUANTO, T_PARA, T_CADA, T_EM,
    T_TAREFA, T_VERDADEIRO, T_FALSO, T_E, T_OU, T_NAO,
    T_IMPORTAR, T_COMO, T_TENTAR, T_CAPTURAR, T_CEDER, T_RELANCAR, T_PRIVADO,
    /* operadores/pontuação */
    T_SETA, T_DEFINE, T_IGUAL, T_DIFERENTE, T_LE, T_GE,
    T_MAIS, T_MENOS, T_VEZES, T_DIV, T_MOD, T_ATRIB,
    T_MENOR, T_MAIOR, T_ABRE_P, T_FECHA_P, T_ABRE_C, T_FECHA_C,
    T_VIRGULA, T_DOISPONTOS, T_PONTO, T_INTERR, T_NEGACAO, T_RETICENCIAS
} TipoToken;

typedef struct {
    TipoToken tipo;
    char *texto;   /* valor textual (identificador, número, string) */
    Lugar onde;    /* de um texto de várias linhas, só a primeira */
} Token;

typedef struct {
    Token *itens;
    int len, cap;
} Tokens;

/* ---------------- AST ---------------- */

typedef enum {
    ND_PROGRAM, ND_FUNC_DECL, ND_TIPO_DECL,
    ND_INTERFACE_DECL,      /* fica junto dos tipos; 'list' tem um ND_FUNC_DECL sem corpo para cada método */
    ND_VAR_DECL, ND_ASSIGN, ND_IF, ND_BLOCK,
    ND_MATCH, ND_MATCH_CASE,
    ND_PAT_CTOR, ND_PAT_LITERAL, ND_PAT_BIND, ND_PAT_WILDCARD,
    ND_RETURN, ND_WHILE, ND_FOREACH, ND_PARAR, ND_CONTINUAR, ND_TASK, ND_EXPR_STMT, ND_TRY, ND_CEDER, ND_RELANCAR,
    ND_LIT_INT, ND_LIT_DEC, ND_LIT_BOOL, ND_LIT_STR_PART,
    ND_STR_INTERP, ND_IDENT, ND_BINARY, ND_UNARY,
    ND_CALL, ND_FIELD, ND_INDEX, ND_PROPAGATE, ND_LIST_LIT, ND_FUNC_LIT, ND_SLICE
} NodeType;

/* ---------------- números e datas (decimal.c, datas.c) ---------------- */

#define DEC_DIGITOS 38   /* no total e, à parte, depois do ponto */
#define DEC_TEXTO 48
/* baixo + alto * 2^64, dividido por 10^escala. Sempre sem zeros à direita; o zero não tem sinal. */
typedef struct { uint64_t baixo, alto; int escala, neg; } Decimal;
/* ARR_METADE: a metade se afasta do zero. ARR_PAR: a metade vai para o dígito par. */
typedef enum { ARR_METADE, ARR_PAR, ARR_PISO, ARR_TETO, ARR_TRUNCAR } Arredondamento;

#define DATA_MAX 3652059   /* 9999-12-31 */
#define DATA_TEXTO 40      /* cabem 10 letras; o resto evita um aviso do compilador */

/* --- tipos estáticos (usados pelo checador, ver checador.c) --- */
typedef enum {
    TB_DESCONHECIDO, TB_INT, TB_DECIMAL, TB_TEXTO, TB_BOOLEANO,
    TB_DATA, TB_LISTA, TB_OPCIONAL, TB_RESULTADO, TB_NOMEADO,
    TB_FUNCAO,              /* 'args' tem o que ela devolve e, depois, os parâmetros; sem 'args', é 'Funcao', qualquer uma */
    TB_TAREFA,              /* na leitura é um TB_NOMEADO: ver resolver_nomes() */
    TB_PARAM                /* o T de 'tipo Pilha<T>', dentro do tipo e dos métodos dele */
} TipoBase;

typedef struct Tipo {
    TipoBase base;
    struct Tipo *p1, *p2;   /* parâmetros genéricos: elemento da Lista, T de Opcional, T/E de Resultado */
    struct Tipo **args; int n_args;   /* o que está escrito entre '<' e '>'; p1 e p2 são os dois primeiros,
                                         menos em TB_NOMEADO, que só usa 'args'. n_args 0 em um tipo com
                                         parâmetros: escrito sem eles, aceita qualquer um */
    int aberto;             /* TB_DESCONHECIDO que o primeiro uso define, ver fixar_tipo() */
    struct Tipo *iguais;    /* anel dos abertos que terão o mesmo tipo; NULL = só este */
    int precisao, escala;   /* limite escrito na anotação: decimal(P, E), ou 32 em inteiro32. 0 = sem limite */
    int minimos, variadico; /* em TB_FUNCAO, quantos argumentos são obrigatórios, e se o último parâmetro é '...' */
    int limitado;           /* há um limite neste tipo ou dentro dele */
    int flexivel;           /* número sem limite de um valor recém-criado, que ainda pode receber um */
    struct Tipo *canonico, **campos;   /* em execução, ver limite_canonico() */
    char *nome;              /* nome do tipo 'tipo Nome(...)' quando base == TB_NOMEADO, ou do parâmetro */
    Lugar onde;              /* em uma anotação, onde o nome está escrito */
} Tipo;

typedef struct Node {
    NodeType tipo;
    Lugar onde;            /* o nome, o sinal ou a palavra que melhor aponta o nó */
    int arquivo;           /* posição em 'arquivos' */
    char *str;             /* nome / operador / campo / texto literal */
    long long ival;
    Decimal dec;
    int bval;
    struct Node *a, *b;     /* filhos nomeados (cond/alvo, valor/índice, etc.) */
    struct Node **list; int list_len; /* corpo de bloco, argumentos, itens, padrões, casos */
    char **names; int names_len;      /* nomes de parâmetros / campos de tipo; em ND_CALL,
                                          nome do argumento nomeado (ou NULL) paralelo a 'list' */
    /* em 'var a, b: T = x', 'names' tem todos os nomes, e 'str', o primeiro */
    Lugar *names_onde;                /* onde cada um está escrito */
    Lugar onde_nome;                  /* o tipo depois de 'em', ou a variável do 'para cada' e do 'capturar' */
    int fim;                          /* primeira linha depois do corpo */
    int simbolo, simbolo_nomes;       /* desta declaração e do primeiro de 'names' (ver criar_simbolo) */
    Tipo *tipo1;                       /* tipo anotado de var/campo, ou retorno de função */
    Tipo **tipos_lista; int tipos_lista_len; /* tipos de parâmetros de função / campos de struct */
    struct Node **defaults;             /* valor default por parâmetro (NULL = sem default),
                                           paralelo a 'names'/'tipos_lista' em ND_FUNC_DECL/ND_FUNC_LIT */
    int variadico;                     /* 1 se o ÚLTIMO parâmetro é '...nome' (coleta o resto
                                           dos argumentos posicionais numa Lista<tipo_declarado>) */
    char **genericos; Lugar *genericos_onde; int n_genericos;   /* em ND_TIPO_DECL e ND_FUNC_DECL, os nomes entre '<' e '>' */
    Tipo *tipo_variadico;              /* Lista<tipo_declarado>, se variadico */
    Tipo **exigencias;                 /* paralelo a 'genericos': a interface de 'T: Interface', ou NULL */
    char *dono;                        /* nome do 'tipo' dono, em ND_FUNC_DECL declarada com
                                           'em TipoNome' — é método, não função livre; o primeiro
                                           parâmetro é a instância (por convenção chamado 'self',
                                           não é palavra reservada) */
    int achado;                        /* onde a execução achou, da última vez, o nome global (ND_IDENT), o tipo (ND_CALL) ou o
                                           método (ND_FIELD) escrito aqui, contando de 1. 0: ainda não procurou; -1: não é um tipo */
} Node;

/* ---------------- valores ---------------- */

typedef enum { V_NULO, V_INT, V_DEC, V_BOOL, V_DATA, V_STR, V_LIST, V_TAGGED, V_STRUCT, V_FUNC, V_BUILTIN, V_TAREFA } ValueType;

/* ---- reference counting das partes de Value que vivem no heap ----
   Strings (V_STR/tag/nome) usam um cabeçalho oculto logo antes do buffer de texto, então
   'Value.str' continua sendo um 'char *' comum no resto do arquivo (nenhum ponto de leitura
   precisa mudar). Listas (V_LIST/V_TAGGED payload/V_STRUCT campos) usam uma caixa explícita
   RcList: além do rc ela carrega 'len'/'cap' compartilhados entre todo alias da mesma lista —
   necessário pra mutação (adicionar/remover) ser visível em toda variável que aponta pra ela,
   não só numa cópia stale de comprimento. Valores que se referem em círculo ficam para ciclos.c. */
typedef struct { int rc; } StrHdr;
#define STR_HDR(s) (((StrHdr *)(void *)(s)) - 1)

/* O que uma lista e um escopo têm em comum para a procura de círculos. Fica no começo dos dois. */
typedef struct Elo {
    struct Elo *ant, *prox;     /* na lista dos acompanhados; ant NULL = não está nela. Na fila de liberação, só prox */
    int de_fora;                /* durante a procura, as referências que não vêm de outro acompanhado */
    char eh_env, eh_tarefa;     /* um Env; ou um Registro, que começa com um RcList. Sem nenhum dos dois, um RcList */
} Elo;

typedef struct RcList {
    Elo elo;
    int rc, len, cap;
    int marca;                  /* posição em um percurso em andamento, a partir de 1; ver aplicar_limite() */
    struct Value **itens;
    Tipo *limite;               /* Lista<decimal(10, 2)>, por exemplo: vale para tudo que for guardado aqui, por
                                   qualquer variável que aponte para cá. NULL = sem limite */
    unsigned mudancas;          /* quantas vezes um item saiu ou mudou de posição: 'para cada' confere a cada volta */
    char fixo;                  /* não pode ser alterado, nem o que está dentro: ver congelar() */
    char visitando;             /* sendo convertida em texto agora: evita laço numa lista que contém a si mesma */
} RcList;

typedef struct Value {
    ValueType tipo;
    int bval;
    union {
        long long ival;        /* V_INT; V_DATA: número do dia */
        Decimal dec;
        struct Env *closure;   /* V_FUNC */
        struct Value (*builtin)(Enlace *en, struct Value *args, int nargs);   /* V_BUILTIN */
    };                         /* cada tipo usa só o seu: sempre conferir 'tipo' antes de ler */
    char *str;                 /* V_STR: com StrHdr oculto antes do buffer. V_TAGGED (tag) e V_STRUCT
                                  (nome): emprestado da árvore, nunca retido nem liberado */
    RcList *list;               /* V_LIST itens, V_TAGGED payload, V_STRUCT valores de campo, V_TAREFA o Registro */
    char **field_names;        /* V_STRUCT — emprestado do Node do 'tipo', nunca liberado por Value */
    Node *func_decl;           /* V_FUNC; V_STRUCT: a declaração do tipo */
} Value;

typedef struct EnvEntry { char *nome; Value valor; } EnvEntry;
typedef struct Env {
    Elo elo;
    struct Env *pai;
    EnvEntry *entradas; int len, cap;
    int rc;
} Env;

/* ---------------- tarefas ---------------- */

/* pilha de retorno via longjmp (implementa 'retornar' e propagação '?'), e pilha de
   tratamento de erro de 'tentar/capturar' (independente da de retorno — ver lancar_erro
   em avaliador.c). Cada 'tarefa' cooperativa (ver tarefas.c) roda na sua
   própria pilha C e por isso PRECISA da sua própria cópia dessas duas
   pilhas — se fossem globais compartilhadas, uma tarefa cedendo o processador no meio de
   uma chamada e outra tarefa começando a chamar funções reaproveitaria os MESMOS índices
   de profundidade pra chamadas totalmente diferentes, corrompendo os jmp_buf de ambas. Por
   isso viraram campos de 'Tarefa', com 'tarefa_atual' apontando pra qual está rodando agora
   (nunca mais de uma por vez — cooperativo, não paralelo de verdade). */
#define MAX_PROFUNDIDADE 512

/* Algo que um trecho em execução precisa soltar ao terminar: o escopo de um bloco ou o valor
   percorrido por 'para cada'/'combinar'. Como 'retornar', '?' e erros saem por longjmp, sem
   passar pelo fim do bloco, quem recebe o salto solta tudo que ficou acima da sua marca. */
typedef struct { Env *env; Value valor; } Vivo;

typedef struct Tarefa {
    void *ctx;                  /* fiber, topo salvo da pilha (TAREFAS_ASM) ou TarefaThread* */
    char *pilha_c;               /* stack C alocado pra essa tarefa (só em TAREFAS_ASM) */
    uintptr_t limite_pilha;      /* endereço mais baixo que a pilha C pode atingir com folga —
                                    ver checar_pilha */
    Node *chamada;                 /* expressão a avaliar (tarefa normal) ou ND_FUNC_DECL de
                                       'principal' (quando eh_principal) */
    Env *env;                      /* ambiente em que a chamada foi originada (NULL na principal) */
    int eh_principal;
    void (*fazer)(Enlace *, void *);   /* na principal da biblioteca, no lugar de 'chamada' */
    void *dado;
    struct Registro *registro;     /* o que 'Tarefa<T>' guarda; NULL na principal */
    jmp_buf falha;                 /* onde cai um erro que ninguém captura */
    int estado;                    /* EM_ANDAMENTO até sair da função, e o final a partir daí */
    Value saida;                   /* o resultado, ou o texto do erro */
    struct Tarefa *esperando;      /* a tarefa de que ela espera o fim, ou NULL */
    Fila espera_por_ela;           /* quem está em 'esperar', na ordem em que começou */
    struct Tarefa *anterior, *seguinte;   /* na lista de todas as tarefas da instância */
    struct Tarefa *ant, *prox;     /* na fila em que está: 'prontas', ou a espera de outra tarefa */
    Fila *fila;                    /* essa fila; NULL enquanto roda */

    jmp_buf *pilha_retorno;
    Value *valor_retorno;
    int profundidade;
    const Node *no_chamada;      /* a última chamada iniciada, para os erros que ela mesma lança */
    jmp_buf *pilha_excecao;
    Value *valor_excecao;
    int pilha_excecao_topo;
    char *capturando;            /* capturando[i]: o 'tentar' i já recebeu seu erro e está no
                                    'capturar' — não recebe outros, e valor_excecao[i] é o erro
                                    que 'relancar' repassa */
    Vivo *vivos; int n_vivos, cap_vivos;
} Tarefa;

/* O que as variáveis do tipo Tarefa<T> têm em comum. Continua depois que a execução, com a pilha e o escopo dela, é liberada. A
   caixa vem primeiro: é contada, solta e acompanhada pela procura de círculos como a de uma lista, e tem o resultado ou o erro. */
typedef enum { EM_ANDAMENTO, CONCLUIDA, FALHOU, CANCELADA } Estado;
typedef struct Registro {
    RcList caixa;
    Estado estado;
    Tarefa *tarefa;                /* a execução; NULL depois de um estado final */
    const Node *onde;              /* a instrução que criou a tarefa, para relatar a falha */
    struct Registro *ant_falha, *prox_falha;   /* em 'falhas' */
    int na_lista, perdida;         /* está em 'falhas'; e não há mais referência a ela, só a dessa lista */
} Registro;

/* ---------------- funções embutidas ---------------- */

typedef struct {
    const char *nome;
    const char *params;   /* uma letra por argumento, conferida antes da execução: i inteiro,
                             n número, t texto, l lista, m lista ou texto, q qualquer.
                             "*" = quantos vierem, de qualquer tipo */
    Tipo *(*checar)(Enlace *en, Tipo **args, int nargs);
    Value (*fn)(Enlace *en, Value *args, int nargs);
} BuiltinDef;
extern const BuiltinDef BUILTINS[];   /* termina com um nome NULL */

/* ---------------- módulos ---------------- */

/* Nomes declarados no topo de um módulo e o nome interno que cada um passa a ter no programa: "3.nome", com o número do arquivo, ou
   "3::nome" se é 'privado' (D70). Nenhum dos dois pode ser escrito no código, e é o mesmo para todos que importam o arquivo. */
typedef struct {
    char **de, **para; int n, cap_de, cap_para;
    int apelidos;   /* 1 = trocar 'apelido.nome' pelo nome interno, em vez de renomear */
} Renomeacao;

/* ---------------- funções de cada parte ---------------- */

/* base.c */
void *xmalloc(Enlace *en, size_t n);
void *xmalloc_pilha(Enlace *en, size_t n);
void xfree(Enlace *en, void *p);
void aplicar_limites_de_uso(Enlace *en, const LimitesDeUso *l);
void contar_tempo(Enlace *en, int liga);
void escrever_erros(Enlace *en, const char *fmt, ...);
void limpar_textos(Enlace *en);
const char *texto_dos_erros(Enlace *en);
void conferir_tempo(Enlace *en, const Node *n);
void *xrealloc(Enlace *en, void *p, size_t n);
char *xstrdup(Enlace *en, const char *s);
char *xstrndup(Enlace *en, const char *s, size_t n);
_Noreturn void erro_fatal(Enlace *en, const char *fmt, ...);
int registrar_arquivo(Enlace *en, char *caminho, char *real);
void diagnosticar(Enlace *en, const char *codigo, Lugar onde, const char *mensagem);
int tamanho_utf8(const unsigned char *s);
void escrever_lugar(Enlace *en, char *buf, size_t tam, int arquivo, int linha, const char *mensagem);
_Noreturn void terminar_verificacao(Enlace *en);
_Noreturn void terminar_leitura(Enlace *en);
void anotar_erro(Enlace *en, const char *codigo, Lugar onde, const char *fmt, ...);
_Noreturn void erro_fonte(Enlace *en, const char *codigo, Lugar onde, const char *fmt, ...);
_Noreturn void erro_arquivo(Enlace *en, const char *codigo, Lugar onde, const char *fmt, const char *caminho);
void checar_aninhamento(Enlace *en, Lugar onde);
int fechar_arquivo(Enlace *en);
char *ler_tudo(Enlace *en, FILE *f, size_t *n);
FILE *abrir_arquivo(Enlace *en, const char *caminho, const char *acesso);
char *ler_fonte(Enlace *en, const Aberto *aberto, FILE *f, const char *caminho, Lugar onde);

/* permissoes.c */
void aplicar_permissoes(Enlace *en, const LimitesDeUso *l, const char *arquivo);
FILE *abrir_autorizado(Enlace *en, const char *caminho, Acesso acesso, int *negado);
char *identificar_arquivo(Enlace *en, const char *caminho, int importado, int *negado);
FILE *abrir_modulo(Enlace *en, const char *real, int *negado);
char *caminho_limpo(Enlace *en, const char *real);
char *caminho_inteiro(Enlace *en, const char *caminho);

/* lexador.c */
void conferir_utf8(Enlace *en, const char *fonte);
Tokens lexar(Enlace *en, const char *fonte, int linha, int coluna, int interpolado);

/* parser.c */
#define MAX_ARGUMENTOS 1000   /* os argumentos ficam na pilha (alloca): têm que caber em TAREFA_FOLGA_PILHA */
Node *node_new(Enlace *en, NodeType tipo, Lugar onde);
void list_add(Enlace *en, Node ***list, int *len, Node *item);
Tipo *tipo_new(Enlace *en, TipoBase base);
Node *parse(Enlace *en, Tokens toks);

/* modulos.c */
void pilha_importacao_push(Enlace *en, int arquivo);
void normalizar_caminho(char *c);
void registrar_apelido(Enlace *en, const Token *apelido, int arquivo);
void usar_apelido(Enlace *en, const char *nome, Lugar onde);
int eh_alias_importado(Enlace *en, const char *nome);
const Apelido *achar_apelido(Enlace *en, int arquivo, const char *nome, size_t n);
char *nome_de_modulo(Enlace *en, const char *apelido, const char *nome);
const char *nome_por_caminho(Enlace *en, const char *caminho);
const char *caminho_ate(Enlace *en, int arquivo);
const char *nome_simples(const char *nome);
const char *arquivo_do_tipo(Enlace *en, const char *nome);
const char *nome_mostrado(Enlace *en, const char *nome);
char *texto_de_tipo(Enlace *en);
void acusar_ciclos(Enlace *en);
void ordenar_por_arquivo(Enlace *en);
const char *como_escrito(const char *nome);
void separar_embutidas(Enlace *en, Node *programa);
void renomear_nos(Enlace *en, Node *n, const Renomeacao *r);
void mesclar_importado(Enlace *en, Node *prog, const char *pedido, const Token *apelido, Lugar onde);

/* decimal.c: as que devolvem int dão 0 se o resultado não cabe */
Decimal dec_de_int(long long i);
int dec_para_int(Decimal d, long long *out);
int dec_zero(Decimal d);
int dec_comparar(Decimal a, Decimal b);
int dec_somar(Decimal a, Decimal b, int menos, Decimal *out);
int dec_multiplicar(Decimal a, Decimal b, Decimal *out);
int dec_dividir(Decimal a, Decimal b, Decimal *out);
Decimal dec_resto(Decimal a, Decimal b);
Decimal dec_arredondar(Decimal d, int casas, Arredondamento modo);
int dec_ajustar(Decimal *d, int precisao, int escala);
Decimal dec_raiz(Decimal d);
int dec_potencia(Decimal base, Decimal expoente, Decimal *out);
int dec_ler(const char *s, Decimal *out);
int dec_texto(Decimal d, char *out);
double dec_para_double(Decimal d);
int dec_de_double(double x, Decimal *out);

/* datas.c */
long long data_montar(long long ano, long long mes, long long dia);
void data_partes(long long n, int *ano, int *mes, int *dia);
int data_dia_semana(long long n);
int data_valida(long long n);
long long data_somar_meses(long long n, long long meses);
long long data_ler(const char *s);
void data_texto(long long n, char *out);
long long data_hoje(void);

/* valores.c */
/* Convenção de posse (igual a toda API refcontada C-style): funções de LEITURA (env_obter,
   acesso a campo/índice de lista, extração de payload de Opcional/Resultado) retêm antes de
   devolver — quem lê fica dono de uma referência própria. Funções de ESCRITA/ARMAZENAMENTO
   (env_definir, env_atribuir, rclist_push) CONSOMEM o valor recebido — quem chama não deve
   reter antes nem liberar depois, a posse passa pro contêiner. Isso é consistente em todo
   avaliador porque toda 'Value' que chega numa função de escrita já veio ou de uma construção
   fresca (dona única) ou de uma leitura (que já reteve sua própria cópia). */
Value v_str(Enlace *en, const char *s);
RcList *rclist_new(Enlace *en);
Registro *registro_new(Enlace *en);
void rclist_release(Enlace *en, RcList *l);
void rclist_push(Enlace *en, RcList *l, Value item);
Value copiar_valor(Enlace *en, Value v, int *tem_fecho);
Value congelar(Enlace *en, Value v);
Value rclist_remove_at(Enlace *en, RcList *l, int idx);
void rclist_trocar(Enlace *en, RcList *l, int idx, Value v);
void esvaziar_lista(Enlace *en, RcList *l);
void esvaziar_env(Enlace *en, Env *e);
Env *env_new(Enlace *en, Env *pai);
void env_release(Enlace *en, Env *e);
void env_definir(Enlace *en, Env *e, const char *nome, Value v);
int env_obter(Env *e, const char *nome, Value *out, int *achado);
int env_atribuir(Enlace *en, Env *e, const char *nome, Value v);
int comparar_numeros(Value a, Value b);
int comparar_valores(Value a, Value b);
int valores_iguais(Enlace *en, Value a, Value b);
void sb_append(Enlace *en, char **buf, size_t *len, size_t *cap, const char *s);
void valor_para_texto_sb(Enlace *en, Value v, char **buf, size_t *len, size_t *cap);
char *valor_para_texto(Enlace *en, Value v);

/* ciclos.c */
void acompanhar(Enlace *en, Elo *e);
void acompanhar_env(Enlace *en, Env *e);
void liberar_ciclos(Enlace *en);

/* avaliador.c */
Env *abrir_escopo(Enlace *en, Env *pai);
void aplicar_limite(Enlace *en, Tipo *t, Value *v, const Node *n);
void soltar_vivos(Enlace *en, int marca);
void soltar_execucao(Enlace *en, Tarefa *t);
extern const char VALOR_FIXO[];
_Noreturn void lancar_valor(Enlace *en, Value v);
_Noreturn void lancar_erro_na_chamada(Enlace *en, const char *fmt, ...);
/* formatador.c */
int formatar_arquivo(Enlace *en, const char *arquivo, FILE *entrada);
/* analise.c */
int criar_simbolo(Enlace *en, const char *classe, const char *nome, Lugar onde, int dono);
void usar_simbolo(Enlace *en, int simbolo, Lugar onde);
void imprimir_simbolos(Enlace *en);
void ler_abertos(Enlace *en, FILE *f);
const Aberto *achar_aberto(Enlace *en, const char *caminho, const char *real);
void descrever_linguagem(Enlace *en);
void imprimir_json(Enlace *en, const char *texto);
const char *palavra_chave(int i);
const char *tipo_nome_legivel(Enlace *en, Tipo *t);

Node *achar_tipo_decl(Enlace *en, const char *nome);
int visivel(Node *decl, int arquivo);
Node *achar_tipo_escrito(Enlace *en, const char *nome, int arquivo);
Node *achar_metodo(Enlace *en, const char *tipo_nome, const char *metodo_nome);
int eh_tag_construtora(const char *nome);
Value chamar_funcao(Enlace *en, Node *decl, Env *closure, Value *args, char **arg_nomes, int nargs);
Value avaliar(Enlace *en, Node *n, Env *env);

/* biblioteca.c */
Value builtin_adicionar(Enlace *en, Value *args, int nargs);
Value builtin_copiar(Enlace *en, Value *args, int nargs);
Value builtin_minimo(Enlace *en, Value *args, int nargs);
Value builtin_maximo(Enlace *en, Value *args, int nargs);
Value builtin_agora_ms(Enlace *en, Value *args, int nargs);
const BuiltinDef *achar_builtin(const char *nome);

/* sugestoes.c */
#define MAX_LETRAS 40   /* nomes maiores só são comparados sem acentos nem maiúsculas */
/* A busca pelo nome mais parecido com 'nome'. 'achado' é NULL se nenhum serve, e 'diferenca' é menor quanto mais parecido. */
typedef struct { const char *nome, *achado; int diferenca, n, letras[MAX_LETRAS]; } Sugestao;
int so_muda_acento(const char *a, const char *b);
Sugestao procurar_parecido(const char *nome);
void considerar(Enlace *en, Sugestao *s, const char *candidato);
const char *voce_quis_dizer(Enlace *en, const char *certo);

/* checador.c */
void checar_programa(Enlace *en, Node *programa);
Tipo *tipo_do_campo(Enlace *en, Node *decl, int i, Tipo *t);
int tipo_cumpre(Enlace *en, Tipo *contrato, char *nome);

/* tarefas.c */
void trocar_para_escalonador(Enlace *en);
void contexto_liberar(Enlace *en, Tarefa *t);
void escalonador_preparar(Enlace *en);
void escalonador_desfazer(Enlace *en);
Value agendar_tarefa(Enlace *en, Node *n, Env *env);
void relatar_falhas(Enlace *en, int todas);
void relatar_depois(Enlace *en, Registro *r);
Value builtin_esperar(Enlace *en, Value *args, int nargs);
Value builtin_cancelar(Enlace *en, Value *args, int nargs);
Tarefa *tarefa_criar_principal(Enlace *en, Node *decl_principal, void (*fazer)(Enlace *, void *), void *dado);
void abandonar_tarefas(Enlace *en);
void escalonador_rodar(Enlace *en, Tarefa *principal);

/* instancia.c */
_Noreturn void encerrar(Enlace *en, int codigo_saida);
int carregar_programa(Enlace *en, const char *arquivo, int biblioteca, FILE *entrada, Node **principal);
Enlace *enlace_abrir(Modo modo, const LimitesDeUso *uso, FILE *saida, FILE *erros);
void enlace_fechar(Enlace *en);
int enlace_executar(Enlace *en, void (*fazer)(Enlace *, void *), void *dado);
int enlace_rodar(const char *arquivo, Modo modo, int biblioteca, const LimitesDeUso *uso, FILE *abertos, FILE *saida, FILE *erros);

/* ---------------- pequenas e chamadas o tempo todo ---------------- */

static inline char *rcstr_retain(char *s) { if (s) STR_HDR(s)->rc++; return s; }
static inline void rcstr_release(Enlace *en, char *s) { if (!s) return; StrHdr *h = STR_HDR(s); if (--h->rc <= 0) xfree(en, h); }
static inline Value v_nulo(void) { return (Value){ .tipo = V_NULO }; }
static inline Value v_int(long long i) { return (Value){ .tipo = V_INT, .ival = i }; }
static inline Value v_dec(Decimal d) { return (Value){ .tipo = V_DEC, .dec = d }; }
static inline Value v_data(long long n) { return (Value){ .tipo = V_DATA, .ival = n }; }
static inline Value v_bool(int b) { return (Value){ .tipo = V_BOOL, .bval = b }; }
static inline RcList *rclist_retain(RcList *l) { if (l) l->rc++; return l; }
static inline void env_retain(Env *e) { if (e) e->rc++; }
static inline void value_retain(Value v) {
    switch (v.tipo) {
        case V_STR: rcstr_retain(v.str); break;
        case V_LIST: case V_TAGGED: case V_STRUCT: case V_TAREFA: rclist_retain(v.list); break;
        case V_FUNC: env_retain(v.closure); break;
        default: break;
    }
}
static inline void value_release(Enlace *en, Value v) {
    switch (v.tipo) {
        case V_STR: rcstr_release(en, v.str); break;
        case V_LIST: case V_TAGGED: case V_STRUCT: case V_TAREFA: rclist_release(en, v.list); break;
        case V_FUNC: env_release(en, v.closure); break;
        default: break;
    }
}
/* Erro limpo ANTES de a pilha C da tarefa estourar. Contar chamadas (MAX_PROFUNDIDADE) não
   basta: o gasto por chamada depende de quanta expressão/bloco há aninhado em cada nível.
   Chamada na entrada de avaliar/executar/chamar_funcao, por onde toda recursão do programa
   passa. Supõe pilha crescendo pra baixo (verdade em x86/ARM). */
static inline void checar_pilha(Enlace *en) {
    if (AQUI_NA_PILHA < en->tarefa_atual->limite_pilha)
        erro_fatal(en, "pilha de chamadas excedida (recursão profunda demais)");
}
/* 'v' como o tipo escrito na anotação o guarda. Por ponteiro: um Value passado por cópia engorda o quadro de
   quem chama, que é recursivo. */
static inline void no_limite(Enlace *en, Tipo *t, Value *v, const Node *n) {
    if (t && t->limitado) aplicar_limite(en, t, v, n);
}
/* Um passo do programa. Na carga, cada token, nó e procura por nome é um. Também em cada volta de um laço em C que pode demorar por causa dos dados. 'n' é a instrução, ou NULL. */
static inline void passo(Enlace *en, const Node *n) { if (--en->passos <= 0) conferir_tempo(en, n); }
/* Chamada a cada instrução: ali nada está pela metade. */
static inline void talvez_liberar_ciclos(Enlace *en) { if (en->alocado >= en->procurar_em) liberar_ciclos(en); }
static inline Decimal em_decimal(Value v) { return v.tipo == V_DEC ? v.dec : dec_de_int(v.ival); }
static inline int eh_numerico(Value v) { return v.tipo == V_INT || v.tipo == V_DEC; }

#endif
