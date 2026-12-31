/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Dos tokens à árvore. */

#include "enlace.h"

Node *node_new(Enlace *en, NodeType tipo, Lugar onde) {
    passo(en, NULL);
    Node *n = xmalloc(en, sizeof(Node));
    memset(n, 0, sizeof(Node));
    n->tipo = tipo;
    n->onde = onde;
    n->arquivo = en->arquivo_atual;
    return n;
}
void list_add(Enlace *en, Node ***list, int *len, Node *item) {
    *list = xrealloc(en, *list, (*len + 1) * sizeof(Node *));
    (*list)[*len] = item;
    (*len)++;
}
/* acrescenta um parâmetro ou campo */
static void names_add(Enlace *en, Node *n, const Token *nome) {
    n->names = xrealloc(en, n->names, (n->names_len + 1) * sizeof(char *));
    n->names_onde = xrealloc(en, n->names_onde, (n->names_len + 1) * sizeof(Lugar));
    n->names[n->names_len] = xstrdup(en, nome->texto);
    n->names_onde[n->names_len++] = nome->onde;
}

/* ---------------- parser ---------------- */

typedef struct { Token *t; int len; int pos; } Parser;

static Node *parse_declaracao_topo(Enlace *en, Parser *p);
static Node **parse_bloco(Enlace *en, Parser *p, int *out_len);
static Node *parse_se_continuacao(Enlace *en, Parser *p);
static Node *parse_instrucao(Enlace *en, Parser *p);
static Node *parse_expressao(Enlace *en, Parser *p);
static Node *parse_ou(Enlace *en, Parser *p);
static Node *parse_e(Enlace *en, Parser *p);
static Node *parse_igualdade(Enlace *en, Parser *p);
static Node *parse_relacional(Enlace *en, Parser *p);
static Node *parse_aditiva(Enlace *en, Parser *p);
static Node *parse_mult(Enlace *en, Parser *p);
static Node *parse_unaria(Enlace *en, Parser *p);
static Node *parse_primaria(Enlace *en, Parser *p);
static Node *parse_postfixa(Enlace *en, Parser *p);

static Token *pk(Parser *p) { return &p->t[p->pos]; }
static int checa(Parser *p, TipoToken t) { return pk(p)->tipo == t; }
static Token *avanca(Parser *p) { Token *tok = &p->t[p->pos]; if (tok->tipo != T_EOF) p->pos++; return tok; }
static Token *espera(Enlace *en, Parser *p, TipoToken t, const char *desc) {
    passo(en, NULL);
    if (!checa(p, t)) {
        /* o que falta no fim de uma linha é dela, mesmo que a leitura só perceba mais abaixo */
        int fim = checa(p, T_NEWLINE) || checa(p, T_EOF) || checa(p, T_DEDENT);
        Lugar onde = pk(p)->onde;
        if (fim && p->pos > 0) { onde = p->t[p->pos - 1].onde; onde.coluna = onde.fim > 0 ? onde.fim - 1 : 0; }
        erro_fonte(en, "E2002", onde, "esperado %s", desc);
    }
    return avanca(p);
}
/* final da mensagem se 't' parece uma das palavras de 'lista' escrita com um engano, ou "" */
static const char *palavra_parecida(Enlace *en, const Token *t, const char *const *lista) {
    if (t->tipo != T_IDENT) return "";
    Sugestao s = procurar_parecido(t->texto);
    for (; *lista; lista++) considerar(en, &s, *lista);
    return voce_quis_dizer(en, s.achado);
}
/* a linha seguinte à do corpo que acabou de ser lido; o que há em branco depois dele ainda é dele */
static int fim_do_corpo(Parser *p) {
    int linha = p->t[p->pos - 1].onde.linha, i = p->pos;
    if (p->t[p->pos - 1].tipo != T_DEDENT) return linha + 1;
    while (p->t[i].tipo == T_DEDENT) i++;
    return p->t[i].tipo == T_EOF ? linha + 1 : linha;
}
static void pula_newlines(Parser *p) { while (checa(p, T_NEWLINE)) avanca(p); }

/* ---- vários erros de uma vez ----
   Cada declaração, instrução e 'caso' é lido por tentar_ler(). Um erro ali dentro volta para cá, o resto
   da linha é ignorado, e a leitura continua na seguinte. O que foi lido só serve para achar os outros
   erros: com um que seja, o programa não passa desta fase. */
typedef struct {
    jmp_buf ponto, *anterior;
    int arquivo, n_pilha_importacao, n_generic_params, n_sombras;
} Retomada;

static void marcar_retomada(Enlace *en, Retomada *r) {
    r->anterior = en->retomada;
    r->arquivo = en->arquivo_atual;
    r->n_pilha_importacao = en->n_pilha_importacao;
    r->n_generic_params = en->n_generic_params_ativos;
    r->n_sombras = en->n_sombras;
    en->retomada = &r->ponto;
}
static void retomar(Enlace *en, const Retomada *r) {
    en->retomada = r->anterior;
    en->arquivo_atual = r->arquivo;
    en->n_pilha_importacao = r->n_pilha_importacao;
    en->n_generic_params_ativos = r->n_generic_params;
    en->n_sombras = r->n_sombras;
}
/* até o fim da linha, passando por cima dos blocos em que se entrou depois de 'nivel' */
static void pular_linha(Parser *p, int nivel) {
    while (!checa(p, T_EOF)) {
        if (checa(p, T_DEDENT) && nivel == 0) return;   /* fim do bloco: é de quem o abriu */
        TipoToken t = avanca(p)->tipo;
        if (t == T_INDENT) nivel++;
        else if (t == T_DEDENT) nivel--;
        if ((t == T_NEWLINE || t == T_DEDENT) && nivel == 0) return;
    }
}
static void parse_casos(Enlace *en, Parser *p, Node *n);
/* depois de um erro no que começou em 'ini', deixa a leitura no começo da instrução seguinte */
static void sincronizar(Enlace *en, Parser *p, int ini) {
    int nivel = 0;
    for (int i = ini; i < p->pos; i++) nivel += p->t[i].tipo == T_INDENT ? 1 : p->t[i].tipo == T_DEDENT ? -1 : 0;
    TipoToken anterior = p->pos > ini ? p->t[p->pos - 1].tipo : T_EOF;
    if (nivel != 0 || (anterior != T_NEWLINE && anterior != T_DEDENT)) pular_linha(p, nivel);
    for (;;) {
        if (checa(p, T_INDENT)) {   /* o bloco de um cabeçalho com erro também pode ter erros */
            Node descarte = {0};
            if (p->t[p->pos + 1].tipo == T_CASO) parse_casos(en, p, &descarte);
            else parse_bloco(en, p, &descarte.list_len);
        } else if (checa(p, T_SENAO) || checa(p, T_SENAOSE) || checa(p, T_CAPTURAR)) pular_linha(p, 0);
        else return;
    }
}
/* o que 'ler' devolver, ou NULL se houver erro */
static Node *tentar_ler(Enlace *en, Parser *p, Node *(*ler)(Enlace *, Parser *)) {
    Retomada r;
    int ini = p->pos;
    marcar_retomada(en, &r);
    if (setjmp(r.ponto) != 0) {
        retomar(en, &r);
        sincronizar(en, p, ini);
        return NULL;
    }
    Node *n = ler(en, p);
    en->retomada = r.anterior;
    return n;
}

Tipo *tipo_new(Enlace *en, TipoBase base) {
    Tipo *t = xmalloc(en, sizeof(Tipo));
    memset(t, 0, sizeof(Tipo));
    t->base = base;
    return t;
}

/* parâmetros genéricos ('T', 'U') do 'tipo Nome<T, U>(...)' sendo parseado no momento —
   ou de 'func nome<T>(...)', usados só enquanto os campos do tipo ou a função inteira são parseados,
   pra 'T' virar TB_PARAM. O T do tipo, nos métodos declarados à parte com 'em Nome', quem resolve é o
   checador (resolver_nomes), porque o tipo pode vir depois deles. */
static void generic_param_ativar(Enlace *en, const char *nome) {
    CRESCER(en->generic_params_ativos, en->n_generic_params_ativos, en->cap_generic_params_ativos);
    en->generic_params_ativos[en->n_generic_params_ativos++] = xstrdup(en, nome);
}
static Tipo *parse_tipo(Enlace *en, Parser *p);
/* '<T, U: Interface>' depois do nome em uma declaração. Quem chama os desativa, tirando n->n_genericos do fim da lista. */
static void parse_genericos(Enlace *en, Parser *p, Node *n) {
    if (!checa(p, T_MENOR)) return;
    do {
        avanca(p);
        Token *t = espera(en, p, T_IDENT, "parâmetro genérico");
        generic_param_ativar(en, t->texto);
        n->genericos_onde = xrealloc(en, n->genericos_onde, (size_t)(n->n_genericos + 1) * sizeof(Lugar));
        n->genericos_onde[n->n_genericos] = t->onde;
        list_add(en, (Node ***)&n->genericos, &n->n_genericos, (Node *)xstrdup(en, t->texto));
        n->exigencias = xrealloc(en, n->exigencias, (size_t)n->n_genericos * sizeof(Tipo *));
        n->exigencias[n->n_genericos - 1] = NULL;
        if (checa(p, T_DOISPONTOS)) { avanca(p); n->exigencias[n->n_genericos - 1] = parse_tipo(en, p); }
    } while (checa(p, T_VIRGULA));
    espera(en, p, T_MAIOR, "'>' fechando parâmetros genéricos");
}
static int eh_generic_param_ativo(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_generic_params_ativos; i++) if (strcmp(en->generic_params_ativos[i], nome) == 0) return 1;
    return 0;
}

static Tipo *parse_tipo(Enlace *en, Parser *p) {
    checar_aninhamento(en, pk(p)->onde);
    if (checa(p, T_FUNC)) {   /* 'func(inteiro, texto) -> texto' */
        Tipo *r = tipo_new(en, TB_FUNCAO);
        r->onde = avanca(p)->onde;
        espera(en, p, T_ABRE_P, "'('");
        list_add(en, (Node ***)&r->args, &r->n_args, NULL);
        while (!checa(p, T_FECHA_P)) {
            list_add(en, (Node ***)&r->args, &r->n_args, (Node *)parse_tipo(en, p));
            if (!checa(p, T_VIRGULA)) break;
            avanca(p);
        }
        espera(en, p, T_FECHA_P, "')'");
        if (checa(p, T_SETA)) { avanca(p); r->args[0] = parse_tipo(en, p); }
        else r->args[0] = tipo_new(en, TB_DESCONHECIDO);
        r->minimos = r->n_args - 1;
        for (int i = 0; i < r->n_args; i++) r->limitado |= r->args[i]->limitado;
        return r;
    }
    Token *escrito = espera(en, p, T_IDENT, "nome de tipo");
    char *nome = xstrdup(en, escrito->texto);
    if (strcmp(nome, "Função") == 0) { xfree(en, nome); nome = xstrdup(en, "Funcao"); }
    if (checa(p, T_PONTO) && eh_alias_importado(en, nome)) {   /* 'apelido.Tipo' */
        avanca(p);
        usar_apelido(en, nome, escrito->onde);
        escrito = espera(en, p, T_IDENT, "nome de tipo");
        char *q = nome_de_modulo(en, nome, escrito->texto);
        xfree(en, nome); nome = q;
    } else if (checa(p, T_PONTO)) {
        const Arquivo *a = &en->arquivos[en->arquivo_atual];
        Sugestao s = procurar_parecido(nome);
        for (int i = 0; i < a->n_apelidos; i++) considerar(en, &s, a->apelidos[i].nome);
        erro_fonte(en, "E2018", escrito->onde, "não há um módulo com o apelido '%s' neste arquivo%s", nome, voce_quis_dizer(en, s.achado));
    }

    if (checa(p, T_MENOR)) {
        avanca(p);
        Tipo **args = NULL; int n_args = 0;
        list_add(en, (Node ***)&args, &n_args, (Node *)parse_tipo(en, p));
        while (checa(p, T_VIRGULA)) { avanca(p); list_add(en, (Node ***)&args, &n_args, (Node *)parse_tipo(en, p)); }
        espera(en, p, T_MAIOR, "'>' fechando tipo genérico");
        TipoBase base = strcmp(nome, "Lista") == 0 ? TB_LISTA
                       : strcmp(nome, "Opcional") == 0 ? TB_OPCIONAL
                       : strcmp(nome, "Resultado") == 0 ? TB_RESULTADO
                       : TB_NOMEADO;
        Tipo *r = tipo_new(en, base);
        r->args = args; r->n_args = n_args; r->nome = nome; r->onde = escrito->onde;
        for (int i = 0; i < n_args; i++) r->limitado |= args[i]->limitado;
        if (base != TB_NOMEADO) { r->p1 = args[0]; r->p2 = n_args > 1 ? args[1] : NULL; }
        return r;
    }
    if (strcmp(nome, "decimal") == 0) {
        Tipo *r = tipo_new(en, TB_DECIMAL);
        r->onde = escrito->onde;
        xfree(en, nome);
        if (checa(p, T_ABRE_P)) {
            avanca(p);
            long long precisao = strtoll(espera(en, p, T_INT, "precisão do decimal")->texto, NULL, 10);
            espera(en, p, T_VIRGULA, "','");
            long long escala = strtoll(espera(en, p, T_INT, "escala do decimal")->texto, NULL, 10);
            espera(en, p, T_FECHA_P, "')'");
            if (precisao < 1 || precisao > DEC_DIGITOS || escala > precisao)
                erro_fonte(en, "E2008", r->onde, "decimal(P, E) precisa de P entre 1 e %d, e de E entre 0 e P", DEC_DIGITOS);
            r->precisao = (int)precisao; r->escala = (int)escala; r->limitado = 1;
        }
        return r;
    }
    if (strcmp(nome, "inteiro") == 0 || strcmp(nome, "inteiro32") == 0 || strcmp(nome, "inteiro64") == 0) {
        Tipo *r = tipo_new(en, TB_INT);
        r->onde = escrito->onde;
        if (nome[7] == '3') { r->precisao = 32; r->limitado = 1; }
        xfree(en, nome);
        return r;
    }
    if (strcmp(nome, "texto") == 0) { xfree(en, nome); return tipo_new(en, TB_TEXTO); }
    if (strcmp(nome, "booleano") == 0) { xfree(en, nome); return tipo_new(en, TB_BOOLEANO); }
    if (strcmp(nome, "data") == 0) { xfree(en, nome); return tipo_new(en, TB_DATA); }
    if (eh_generic_param_ativo(en, nome)) {
        Tipo *r = tipo_new(en, TB_PARAM);
        r->nome = nome; r->onde = escrito->onde;
        return r;
    }
    /* tipo nomeado (struct definida pelo usuário), ou qualquer função */
    Tipo *r = tipo_new(en, strcmp(nome, "Funcao") == 0 ? TB_FUNCAO : TB_NOMEADO);
    r->nome = nome; r->onde = escrito->onde;
    return r;
}

static Tipo *copiar_tipo(Enlace *en, const Tipo *t) {
    if (!t) return NULL;
    Tipo *r = tipo_new(en, t->base);
    r->onde = t->onde; r->precisao = t->precisao; r->escala = t->escala; r->limitado = t->limitado;
    r->minimos = t->minimos; r->variadico = t->variadico;
    r->nome = t->nome ? xstrdup(en, t->nome) : NULL;
    for (int i = 0; i < t->n_args; i++) list_add(en, (Node ***)&r->args, &r->n_args, (Node *)copiar_tipo(en, t->args[i]));
    if (t->p1) r->p1 = r->args[0];
    if (t->p2) r->p2 = r->args[1];
    return r;
}
static _Noreturn void erro_sozinho(Enlace *en, Lugar onde) {
    erro_fonte(en, "E2007", onde, "parâmetro com '...' ou valor padrão precisa ser declarado sozinho, com o próprio tipo");
}
/* 'nome: tipo' ou, com o mesmo tipo para todos, 'a, b: tipo'. Cada nome fica com uma cópia do tipo, que a
   renomeação de módulos altera. Devolve quantos nomes leu. */
static int parse_nomes_com_tipo(Enlace *en, Parser *p, Node *n, const char *desc) {
    int ini = n->names_len;
    names_add(en, n, espera(en, p, T_IDENT, desc));
    while (checa(p, T_VIRGULA)) {
        avanca(p);
        if (checa(p, T_RETICENCIAS)) erro_sozinho(en, pk(p)->onde);
        names_add(en, n, espera(en, p, T_IDENT, desc));
    }
    espera(en, p, T_DOISPONTOS, "':'");
    Tipo *t = parse_tipo(en, p);
    for (int i = ini; i < n->names_len; i++)
        list_add(en, (Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)(i == ini ? t : copiar_tipo(en, t)));
    return n->names_len - ini;
}

static Node *parse_padrao(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    checar_aninhamento(en, onde);
    if (checa(p, T_INT) || checa(p, T_DEC) || checa(p, T_STR) || checa(p, T_VERDADEIRO) || checa(p, T_FALSO)) {
        Node *n = node_new(en, ND_PAT_LITERAL, onde);
        n->a = parse_primaria(en, p);
        return n;
    }
    if (checa(p, T_MENOS) && (p->t[p->pos + 1].tipo == T_INT || p->t[p->pos + 1].tipo == T_DEC)) {
        Node *n = node_new(en, ND_PAT_LITERAL, onde);
        n->a = parse_unaria(en, p);
        return n;
    }
    Token *id = espera(en, p, T_IDENT, "identificador de padrão");
    if (strcmp(id->texto, "_") == 0) return node_new(en, ND_PAT_WILDCARD, onde);
    if (checa(p, T_ABRE_P)) {
        avanca(p);
        Node *n = node_new(en, ND_PAT_CTOR, onde);
        n->str = xstrdup(en, id->texto);
        if (!checa(p, T_FECHA_P)) {
            list_add(en, &n->list, &n->list_len, parse_padrao(en, p));
            while (checa(p, T_VIRGULA)) { avanca(p); list_add(en, &n->list, &n->list_len, parse_padrao(en, p)); }
        }
        espera(en, p, T_FECHA_P, "')'");
        return n;
    }
    /* 'Nada'/'Algo'/'Ok'/'Erro' sem parênteses é o construtor, com qualquer conteúdo (bval) —
       não uma variável nova com esse nome, que casaria com tudo */
    int construtor = eh_tag_construtora(id->texto);
    Node *n = node_new(en, construtor ? ND_PAT_CTOR : ND_PAT_BIND, onde);
    n->str = xstrdup(en, id->texto);
    n->bval = construtor;
    return n;
}

/* Se o módulo não puder ser lido, o apelido vale assim mesmo: 'apelido.Tipo' não é outro erro. */
static Node *ler_modulo(Enlace *en, const Token *caminho, const Token *apelido) {
    if (en->modo == FORMATAR || en->modo == CONFERIR_FORMATO) { registrar_apelido(en, apelido, -1); return NULL; }   /* só importa este arquivo */
    Retomada r;
    marcar_retomada(en, &r);
    if (setjmp(r.ponto) != 0) {
        retomar(en, &r);
        registrar_apelido(en, apelido, -1);
        return NULL;
    }
    Node *modulo = node_new(en, ND_PROGRAM, caminho->onde);
    mesclar_importado(en, modulo, caminho->texto, apelido, caminho->onde);
    en->retomada = r.anterior;
    return modulo;
}
static Node *parse_importar(Enlace *en, Parser *p) {
    avanca(p); /* importar */
    Token *caminho_tok = espera(en, p, T_STR, "caminho do arquivo (texto)");
    espera(en, p, T_COMO, "'como'");
    Token *apelido_tok = espera(en, p, T_IDENT, "apelido do módulo");
    espera(en, p, T_NEWLINE, "quebra de linha");
    if (en->modo != FORMATAR && en->modo != CONFERIR_FORMATO && eh_alias_importado(en, apelido_tok->texto))
        erro_fonte(en, "E6008", apelido_tok->onde, "já existe um módulo com o apelido '%s' neste arquivo", apelido_tok->texto);
    return ler_modulo(en, caminho_tok, apelido_tok);
}
/* uma declaração, com 'apelido.nome' já resolvido */
static Node *parse_declaracao(Enlace *en, Parser *p) {
    Node *d = parse_declaracao_topo(en, p);
    if (en->arquivos[en->arquivo_atual].n_apelidos) renomear_nos(en, d, &(Renomeacao){ .apelidos = 1 });
    return d;
}

static Node *parse_programa(Enlace *en, Parser *p) {
    Node *prog = node_new(en, ND_PROGRAM, (Lugar){1, 0, 0});
    pula_newlines(p);
    while (!checa(p, T_EOF)) {
        int importa = checa(p, T_IMPORTAR);
        Node *d = tentar_ler(en, p, importa ? parse_importar : parse_declaracao);
        if (d && !importa) list_add(en, &prog->list, &prog->list_len, d);
        for (int i = 0; d && importa && i < d->list_len; i++) list_add(en, &prog->list, &prog->list_len, d->list[i]);
        pula_newlines(p);
    }
    return prog;
}

/* lista de parâmetros: 'nome [, nome] : tipo [= default]' repetido por vírgula, com um opcional
   '...' antes do ÚLTIMO nome marcando parâmetro variádico (coleta o resto dos argumentos
   posicionais numa Lista<tipo_declarado>). Compartilhado por 'func nome(...)' de topo e
   por lambdas 'func(...)'. */
static void parse_parametros(Enlace *en, Parser *p, Node *n) {
    if (checa(p, T_FECHA_P)) return;
    for (;;) {
        int este_variadico = 0;
        if (checa(p, T_RETICENCIAS)) { avanca(p); este_variadico = 1; }
        int quantos = parse_nomes_com_tipo(en, p, n, "nome de parâmetro");
        if (quantos > 1 && (este_variadico || checa(p, T_ATRIB))) erro_sozinho(en, pk(p)->onde);
        n->defaults = xrealloc(en, n->defaults, n->names_len * sizeof(Node *));
        for (int i = n->names_len - quantos; i < n->names_len; i++) n->defaults[i] = NULL;
        if (checa(p, T_ATRIB)) { avanca(p); n->defaults[n->names_len - 1] = parse_expressao(en, p); }
        if (este_variadico) {
            n->variadico = 1;
            if (checa(p, T_VIRGULA)) erro_fonte(en, "E2003", pk(p)->onde, "parâmetro '...' variádico precisa ser o último");
            break;
        }
        if (!checa(p, T_VIRGULA)) break;
        avanca(p);
    }
}

static Node *parse_funcao(Enlace *en, Parser *p) {
    avanca(p); /* func */
    Token *nome = espera(en, p, T_IDENT, "nome da função");
    Node *n = node_new(en, ND_FUNC_DECL, nome->onde);
    n->str = xstrdup(en, nome->texto);
    parse_genericos(en, p, n);
    espera(en, p, T_ABRE_P, "'('");
    parse_parametros(en, p, n);
    espera(en, p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    /* 'em TipoNome' marca a função como MÉTODO de TipoNome — primeiro parâmetro é a
       instância (self), chamado como 'instancia.nome(resto)' em vez de por nome livre */
    if (checa(p, T_EM)) { avanca(p); Token *t = espera(en, p, T_IDENT, "nome do escopo"); n->dono = xstrdup(en, t->texto); n->onde_nome = t->onde; }
    espera(en, p, T_DOISPONTOS, "':'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    n->list = parse_bloco(en, p, &n->list_len);
    n->fim = fim_do_corpo(p);
    en->n_generic_params_ativos -= n->n_genericos;
    return n;
}

/* função anônima (closure) como expressão: 'func(params) [-> tipo]: expressão'. Corpo é
   SEMPRE uma expressão única com retorno implícito (sem 'retornar') — diferente de 'func'
   no nível de topo, que sempre usa bloco com 'retornar' explícito. Duas razões pra essa
   forma reduzida, e não um bloco completo: (1) é a única que funciona dentro dos
   parênteses de uma chamada — o lexador suprime NEWLINE ali (ver 'profundidade_parenteses'
   no lexador), então um corpo em bloco (que depende de NEWLINE+INDENT+DEDENT) não teria
   como ser reconhecido; (2) mesmo fora de parênteses, um corpo em bloco consumiria o
   NEWLINE/DEDENT que a instrução externa ('var x := func(...): ...') também esperava pra
   terminar a própria linha — precisaria de um mecanismo de "a expressão já consumiu meu
   terminador" que não existe hoje no parser. Pra corpos com múltiplas instruções, declare
   uma função nomeada normal e passe-a por nome (funções de topo já são valores de primeira
   classe) — só falta closure sobre variável local, que é exatamente o que esta forma reduzida
   cobre. */
static Node *parse_func_lit(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p); /* func */
    Node *n = node_new(en, ND_FUNC_LIT, onde);
    espera(en, p, T_ABRE_P, "'('");
    parse_parametros(en, p, n);
    espera(en, p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    espera(en, p, T_DOISPONTOS, "':'");
    Node *corpo = parse_expressao(en, p);
    Node *ret = node_new(en, ND_RETURN, corpo->onde);
    ret->a = corpo;
    list_add(en, &n->list, &n->list_len, ret);
    n->fim = p->t[p->pos - 1].onde.linha + 1;
    return n;
}

/* 'fixo' e 'interface' não são reservadas (D57): só abrem uma declaração quando vêm antes de outro nome */
static int palavra_antes_de(Parser *p, const char *palavra, TipoToken seguinte) {
    return checa(p, T_IDENT) && p->t[p->pos + 1].tipo == seguinte && strcmp(pk(p)->texto, palavra) == 0;
}
static Node *parse_tipo_decl(Enlace *en, Parser *p) {
    avanca(p); /* tipo */
    /* até a v0.12, 'escopo' era aceita aqui, sem efeito */
    if (palavra_antes_de(p, "escopo", T_IDENT)) erro_fonte(en, "E2017", pk(p)->onde, "'escopo' não é mais aceita antes do nome; escreva 'tipo %s(...)'", p->t[p->pos + 1].texto);
    Token *nome = espera(en, p, T_IDENT, "nome do tipo");
    Node *n = node_new(en, ND_TIPO_DECL, nome->onde);
    n->str = xstrdup(en, nome->texto);
    parse_genericos(en, p, n);
    espera(en, p, T_ABRE_P, "'('");
    parse_nomes_com_tipo(en, p, n, "campo");
    while (checa(p, T_VIRGULA)) { avanca(p); parse_nomes_com_tipo(en, p, n, "campo"); }
    espera(en, p, T_FECHA_P, "')'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    en->n_generic_params_ativos -= n->n_genericos;
    return n;
}

/* 'func nome(a: tipo) -> tipo', como o método é chamado: sem a instância */
static Node *parse_assinatura(Enlace *en, Parser *p) {
    if (!checa(p, T_FUNC)) erro_fonte(en, "E2009", pk(p)->onde, "uma interface só tem métodos sem corpo, como 'func nome() -> texto'");
    avanca(p);
    Token *nome = espera(en, p, T_IDENT, "nome do método");
    Node *n = node_new(en, ND_FUNC_DECL, nome->onde);
    n->str = xstrdup(en, nome->texto);
    espera(en, p, T_ABRE_P, "'('");
    parse_parametros(en, p, n);
    for (int i = 0; i < n->names_len; i++)
        if (n->defaults[i] || n->variadico) erro_fonte(en, "E2010", nome->onde, "um método de interface não tem '...' nem valor padrão");
    espera(en, p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    if (checa(p, T_DOISPONTOS)) erro_fonte(en, "E2011", pk(p)->onde, "um método de interface não tem corpo: ele é escrito em cada tipo");
    espera(en, p, T_NEWLINE, "quebra de linha");
    n->fim = nome->onde.linha + 1;
    return n;
}
static int eh_interface(Parser *p) { return palavra_antes_de(p, "interface", T_IDENT); }
static int eh_interface_sem_nome(Parser *p) { return palavra_antes_de(p, "interface", T_DOISPONTOS) || palavra_antes_de(p, "interface", T_MENOR); }
static _Noreturn void falta_nome_interface(Enlace *en, Lugar onde) { erro_fonte(en, "E2015", onde, "falta o nome da interface, como em 'interface Nome:'"); }
static Node *parse_interface(Enlace *en, Parser *p) {
    int sem_nome = eh_interface_sem_nome(p);
    Token *nome = avanca(p); /* interface */
    if (!sem_nome) nome = espera(en, p, T_IDENT, "nome da interface");
    Node *n = node_new(en, ND_INTERFACE_DECL, nome->onde);
    n->str = xstrdup(en, nome->texto);
    parse_genericos(en, p, n);
    int tem_corpo = checa(p, T_DOISPONTOS) && p->t[p->pos + 1].tipo == T_NEWLINE && p->t[p->pos + 2].tipo == T_INDENT;
    if (sem_nome && !tem_corpo) falta_nome_interface(en, nome->onde);
    espera(en, p, T_DOISPONTOS, "':'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    espera(en, p, T_INDENT, "aumento de indentação");
    while (!checa(p, T_DEDENT)) {
        Node *m = tentar_ler(en, p, parse_assinatura);
        if (m) list_add(en, &n->list, &n->list_len, m);
    }
    espera(en, p, T_DEDENT, "fim de bloco");
    n->fim = fim_do_corpo(p);
    en->n_generic_params_ativos -= n->n_genericos;
    /* só agora, para os métodos serem lidos como métodos e não virarem outros erros */
    if (sem_nome) falta_nome_interface(en, nome->onde);
    return n;
}

static Node *parse_declaracao_topo(Enlace *en, Parser *p) {
    /* 'privado' marca a declaração como não-exportável quando o arquivo é importado (ver
       'importar', mesclar_importado) — reaproveita 'bval' (não usado em ND_FUNC_DECL/
       ND_TIPO_DECL) como flag. Continua chamável por nome não-qualificado dentro do
       próprio arquivo, só não vira 'apelido.nome' pra quem importa. */
    int privado = 0;
    if (checa(p, T_PRIVADO)) { avanca(p); privado = 1; }
    Node *n;
    if (checa(p, T_FUNC)) n = parse_funcao(en, p);
    else if (checa(p, T_TIPO)) n = parse_tipo_decl(en, p);
    else if (eh_interface(p) || eh_interface_sem_nome(p)) n = parse_interface(en, p);
    else {
        static const char *const TOPO[] = {"func", "tipo", "interface", "importar", "privado", NULL};
        erro_fonte(en, "E2004", pk(p)->onde, "declaração de topo inesperada%s", palavra_parecida(en, pk(p), TOPO));
    }
    n->bval = privado;
    return n;
}

static Node **parse_corpo(Enlace *en, Parser *p, int *out_len) {
    checar_aninhamento(en, pk(p)->onde);
    if (checa(p, T_NEWLINE)) {
        avanca(p);
        return parse_bloco(en, p, out_len);
    }
    Node **corpo = xmalloc(en, sizeof(Node *));
    corpo[0] = parse_instrucao(en, p);
    *out_len = 1;
    return corpo;
}

static Node **parse_bloco(Enlace *en, Parser *p, int *out_len) {
    checar_aninhamento(en, pk(p)->onde);
    espera(en, p, T_INDENT, "aumento de indentação");
    Node **lst = NULL; int len = 0;
    while (!checa(p, T_DEDENT)) {
        Node *n = tentar_ler(en, p, parse_instrucao);
        if (n) list_add(en, &lst, &len, n);
    }
    espera(en, p, T_DEDENT, "fim de bloco");
    *out_len = len;
    return lst;
}

static int eh_fixo(Parser *p) { return palavra_antes_de(p, "fixo", T_IDENT); }
static Node *parse_var_decl(Enlace *en, Parser *p) {
    int fixo = eh_fixo(p);
    avanca(p); /* var */
    Token *nome = espera(en, p, T_IDENT, "nome de variável");
    Node *n = node_new(en, ND_VAR_DECL, nome->onde);
    n->bval = fixo;
    n->str = xstrdup(en, nome->texto);
    int grupo = checa(p, T_VIRGULA);
    if (grupo) names_add(en, n, nome);
    while (checa(p, T_VIRGULA)) { avanca(p); names_add(en, n, espera(en, p, T_IDENT, "nome de variável")); }
    if (checa(p, T_DOISPONTOS)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    /* 'var a, b := f()' fica reservado para receber vários resultados (D27) */
    else if (grupo) erro_fonte(en, "E2012", nome->onde, "para dar o mesmo valor a várias variáveis, declare o tipo, como em 'var a, b: inteiro = 0'");
    if (grupo && checa(p, T_DEFINE)) erro_fonte(en, "E2013", pk(p)->onde, "para dar o mesmo valor a várias variáveis, use '=' depois do tipo, e não ':='");
    if (checa(p, T_DEFINE)) avanca(p); else espera(en, p, T_ATRIB, "'=' ou ':='");
    n->a = parse_expressao(en, p);
    espera(en, p, T_NEWLINE, "quebra de linha");
    return n;
}

static Node *parse_se(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p); /* se */
    Node *n = node_new(en, ND_IF, onde);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    Node **entao; int entao_len;
    entao = parse_corpo(en, p, &entao_len);
    n->list = entao; n->list_len = entao_len;
    n->fim = fim_do_corpo(p);
    if (checa(p, T_SENAOSE)) {
        n->b = parse_se_continuacao(en, p); /* declarado abaixo */
    } else if (checa(p, T_SENAO)) {
        avanca(p); espera(en, p, T_DOISPONTOS, "':'");
        Node *bloco = node_new(en, ND_BLOCK, onde);
        bloco->list = parse_corpo(en, p, &bloco->list_len);
        bloco->fim = fim_do_corpo(p);
        n->b = bloco;
    }
    return n;
}

/* 'tentar: bloco capturar nome: bloco' — captura exceções lançadas (por 'lancar_erro' no
   avaliador.c) dentro do bloco 'tentar', inclusive as lançadas várias
   chamadas de função abaixo, não só diretamente no bloco. 'nome' é ligado ao valor lançado
   (hoje sempre um 'texto' com a mensagem) dentro do bloco 'capturar'. */
static Node *parse_tentar(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p); /* tentar */
    Node *n = node_new(en, ND_TRY, onde);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    n->fim = fim_do_corpo(p);
    espera(en, p, T_CAPTURAR, "'capturar'");
    Token *nome = espera(en, p, T_IDENT, "nome da variável de erro");
    n->str = xstrdup(en, nome->texto); n->onde_nome = nome->onde;
    espera(en, p, T_DOISPONTOS, "':'");
    Node *bloco = node_new(en, ND_BLOCK, onde);
    bloco->list = parse_corpo(en, p, &bloco->list_len);
    bloco->fim = fim_do_corpo(p);
    n->b = bloco;
    return n;
}

static Node *parse_se_continuacao(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    checar_aninhamento(en, onde);
    avanca(p); /* senaose */
    Node *n = node_new(en, ND_IF, onde);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    n->fim = fim_do_corpo(p);
    if (checa(p, T_SENAOSE)) {
        n->b = parse_se_continuacao(en, p);
    } else if (checa(p, T_SENAO)) {
        avanca(p); espera(en, p, T_DOISPONTOS, "':'");
        Node *bloco = node_new(en, ND_BLOCK, onde);
        bloco->list = parse_corpo(en, p, &bloco->list_len);
        bloco->fim = fim_do_corpo(p);
        n->b = bloco;
    }
    return n;
}

static Node *parse_clausula_caso(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p); /* caso */
    Node *n = node_new(en, ND_MATCH_CASE, onde);
    n->a = parse_padrao(en, p);
    if (checa(p, T_SE)) { avanca(p); n->b = parse_expressao(en, p); }
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    n->fim = fim_do_corpo(p);
    return n;
}

static void parse_casos(Enlace *en, Parser *p, Node *n) {
    espera(en, p, T_INDENT, "bloco de casos");
    while (checa(p, T_CASO)) {
        Node *caso = tentar_ler(en, p, parse_clausula_caso);
        if (caso) list_add(en, &n->list, &n->list_len, caso);
    }
    espera(en, p, T_DEDENT, "fim do 'combinar'");
}
static Node *parse_combinar(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p); /* combinar */
    Node *n = node_new(en, ND_MATCH, onde);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    parse_casos(en, p, n);
    return n;
}

static Node *parse_retornar(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p);
    Node *n = node_new(en, ND_RETURN, onde);
    if (!checa(p, T_NEWLINE)) n->a = parse_expressao(en, p);
    espera(en, p, T_NEWLINE, "quebra de linha");
    return n;
}

static Node *parse_enquanto(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p);
    Node *n = node_new(en, ND_WHILE, onde);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    n->fim = fim_do_corpo(p);
    return n;
}

static Node *parse_para_cada(Enlace *en, Parser *p) {
    Lugar onde = pk(p)->onde;
    avanca(p); /* para */
    espera(en, p, T_CADA, "'cada'");
    Node *n = node_new(en, ND_FOREACH, onde);
    Token *nome = espera(en, p, T_IDENT, "variável do laço");
    n->str = xstrdup(en, nome->texto); n->onde_nome = nome->onde;
    espera(en, p, T_EM, "'em'");
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    n->fim = fim_do_corpo(p);
    return n;
}

static Node *parse_instrucao(Enlace *en, Parser *p) {
    if (checa(p, T_VAR) || eh_fixo(p)) return parse_var_decl(en, p);
    /* nenhuma instrução começa por um nome seguido de ':=' ou ':' */
    if (palavra_antes_de(p, "fixo", T_DEFINE) || palavra_antes_de(p, "fixo", T_DOISPONTOS))
        erro_fonte(en, "E2014", p->t[p->pos + 1].onde, "falta o nome da variável, como em 'fixo x := 1'");
    int parar = palavra_antes_de(p, "parar", T_NEWLINE);
    if (parar || palavra_antes_de(p, "continuar", T_NEWLINE)) {   /* sozinhas na linha; nos outros lugares, são nomes */
        Lugar onde = avanca(p)->onde;
        avanca(p);
        return node_new(en, parar ? ND_PARAR : ND_CONTINUAR, onde);
    }
    if (checa(p, T_SE)) return parse_se(en, p);
    if (checa(p, T_COMBINAR)) return parse_combinar(en, p);
    if (checa(p, T_RETORNAR)) return parse_retornar(en, p);
    if (checa(p, T_ENQUANTO)) return parse_enquanto(en, p);
    if (checa(p, T_PARA)) return parse_para_cada(en, p);
    if (checa(p, T_TENTAR)) return parse_tentar(en, p);
    if (checa(p, T_CEDER)) {
        Lugar onde = pk(p)->onde;
        avanca(p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return node_new(en, ND_CEDER, onde);
    }
    if (checa(p, T_RELANCAR)) {
        Lugar onde = pk(p)->onde;
        avanca(p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return node_new(en, ND_RELANCAR, onde);
    }
    if (checa(p, T_TAREFA)) {
        Lugar onde = pk(p)->onde;
        avanca(p);
        Node *n = node_new(en, ND_TASK, onde);
        n->a = parse_expressao(en, p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return n;
    }
    const Token *primeira = pk(p);
    Lugar onde = primeira->onde;
    Node *expr = parse_expressao(en, p);
    if (checa(p, T_ATRIB)) {
        avanca(p);
        Node *n = node_new(en, ND_ASSIGN, onde);
        n->a = expr;
        n->b = parse_expressao(en, p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return n;
    }
    if (!checa(p, T_NEWLINE)) {   /* 'enquato x < 3:' é um nome seguido de outro */
        static const char *const INSTRUCOES[] = {"var", "fixo", "combinar", "caso", "retornar", "enquanto", "para", "tarefa", "tentar", "capturar", "senao", "senaose", NULL};
        const char *certa = palavra_parecida(en, primeira, INSTRUCOES);
        char falta[400];
        snprintf(falta, sizeof falta, "quebra de linha%s", certa);
        if (*certa) erro_fonte(en, "E2002", onde, "esperado %s", falta);
    }
    espera(en, p, T_NEWLINE, "quebra de linha");
    if (expr->tipo == ND_IDENT) expr->bval = 1;   /* ver parecido_visivel */
    Node *n = node_new(en, ND_EXPR_STMT, onde);
    n->a = expr;
    return n;
}

/* ---------------- expressões ---------------- */

static Node *parse_expressao(Enlace *en, Parser *p) { checar_aninhamento(en, pk(p)->onde); return parse_ou(en, p); }

static Node *parse_ou(Enlace *en, Parser *p) {
    Node *esq = parse_e(en, p);
    while (checa(p, T_OU)) { Lugar l = pk(p)->onde; avanca(p);
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, "ou"); n->a = esq; n->b = parse_e(en, p); esq = n; }
    return esq;
}
static Node *parse_e(Enlace *en, Parser *p) {
    Node *esq = parse_igualdade(en, p);
    while (checa(p, T_E)) { Lugar l = pk(p)->onde; avanca(p);
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, "e"); n->a = esq; n->b = parse_igualdade(en, p); esq = n; }
    return esq;
}
static Node *parse_igualdade(Enlace *en, Parser *p) {
    Node *esq = parse_relacional(en, p);
    while (checa(p, T_IGUAL) || checa(p, T_DIFERENTE)) {
        Lugar l = pk(p)->onde; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, op == T_IGUAL ? "==" : "!=");
        n->a = esq; n->b = parse_relacional(en, p); esq = n;
    }
    return esq;
}
static Node *parse_relacional(Enlace *en, Parser *p) {
    Node *esq = parse_aditiva(en, p);
    while (checa(p, T_MENOR) || checa(p, T_MAIOR) || checa(p, T_LE) || checa(p, T_GE)) {
        Lugar l = pk(p)->onde; TipoToken op = avanca(p)->tipo;
        const char *s = op == T_MENOR ? "<" : op == T_MAIOR ? ">" : op == T_LE ? "<=" : ">=";
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, s); n->a = esq; n->b = parse_aditiva(en, p); esq = n;
    }
    return esq;
}
static Node *parse_aditiva(Enlace *en, Parser *p) {
    Node *esq = parse_mult(en, p);
    while (checa(p, T_MAIS) || checa(p, T_MENOS)) {
        Lugar l = pk(p)->onde; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, op == T_MAIS ? "+" : "-");
        n->a = esq; n->b = parse_mult(en, p); esq = n;
    }
    return esq;
}
static Node *parse_mult(Enlace *en, Parser *p) {
    Node *esq = parse_unaria(en, p);
    while (checa(p, T_VEZES) || checa(p, T_DIV) || checa(p, T_MOD)) {
        Lugar l = pk(p)->onde; TipoToken op = avanca(p)->tipo;
        const char *s = op == T_VEZES ? "*" : op == T_DIV ? "/" : "%";
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, s); n->a = esq; n->b = parse_unaria(en, p); esq = n;
    }
    return esq;
}
static Node *parse_unaria(Enlace *en, Parser *p) {
    checar_aninhamento(en, pk(p)->onde);
    /* o menor inteiro64 não cabe como "menos o maior": o número sozinho já passaria do limite */
    if (checa(p, T_MENOS) && p->t[p->pos + 1].tipo == T_INT && strcmp(p->t[p->pos + 1].texto, "9223372036854775808") == 0) {
        Node *n = node_new(en, ND_LIT_INT, avanca(p)->onde);
        avanca(p);
        n->ival = LLONG_MIN;
        return n;
    }
    if (checa(p, T_NAO) || checa(p, T_NEGACAO) || checa(p, T_MENOS)) {
        Lugar l = pk(p)->onde; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(en, ND_UNARY, l);
        n->str = xstrdup(en, op == T_MENOS ? "-" : "nao");
        n->a = parse_unaria(en, p);
        return n;
    }
    return parse_postfixa(en, p);
}

static Node *parse_texto_interpolado(Enlace *en, const char *bruto, Lugar onde) {
    Node *n = node_new(en, ND_STR_INTERP, onde);
    size_t comeco = 0;                        /* da linha, em 'bruto' */
    int linha = onde.linha, coluna = onde.coluna + 1;   /* depois das aspas */
#define TRECHO(ini, fim) ((Lugar){linha, (int)((ini) - comeco) + coluna, (int)((fim) - comeco) + coluna})
    size_t len = strlen(bruto);
    char *lit = xmalloc(en, len + 1); size_t lit_len = 0;   /* trecho literal, já sem escapes */
    for (size_t i = 0; ; i++) {
        if ((i >= len || bruto[i] == '{') && lit_len > 0) {
            Node *parte = node_new(en, ND_LIT_STR_PART, TRECHO(i, i));
            parte->str = xstrndup(en, lit, lit_len);
            list_add(en, &n->list, &n->list_len, parte);
            lit_len = 0;
        }
        if (i >= len) break;
        char c = bruto[i];
        if (c == '\n') { linha++; comeco = i + 1; coluna = 0; }
        if (c == '\\') {
            c = bruto[++i];
            switch (c) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case '"': case '\\': case '{': case '}': break;
                default: erro_fonte(en, "E1005", TRECHO(i - 1, i + 1), "'\\%c' não é um escape conhecido (use \\\\ para uma barra invertida)", c ? c : ' ');
            }
        } else if (c == '{') {
            size_t fim = i + 1;
            for (int prof = 1; fim < len; fim++) {
                if (bruto[fim] == '{') prof++;
                else if (bruto[fim] == '}' && --prof == 0) break;
            }
            if (fim >= len) erro_fonte(en, "E1006", TRECHO(i, i + 1), "falta '}' no texto (use \\{ para uma chave literal)");
            char *sub = xmalloc(en, fim - i); size_t k = 0;
            int texto_aberto = 0;
            for (size_t j = i + 1; j < fim; j++) {
                if (bruto[j] == '\\' && bruto[j + 1] == '"') {   /* aspas dentro da expressão */
                    if (k > 0 && sub[k - 1] == '\\') continue;   /* e dentro de um texto dela */
                    /* um espaço, do lado de fora do texto, no lugar da barra: as colunas não mudam */
                    sub[k++] = texto_aberto ? '"' : ' ';
                    sub[k++] = texto_aberto ? ' ' : '"';
                    texto_aberto = !texto_aberto;
                    j++;
                    continue;
                }
                sub[k++] = bruto[j];
            }
            sub[k] = 0;
            Tokens toks = lexar(en, sub, linha, TRECHO(i + 1, i + 1).coluna, 1);
            Parser sub_p = { toks.itens, toks.len, 0 };
            pula_newlines(&sub_p);
            if (checa(&sub_p, T_EOF)) erro_fonte(en, "E1007", TRECHO(i, fim + 1), "'{}' vazio no texto (use \\{ para uma chave literal)");
            list_add(en, &n->list, &n->list_len, parse_expressao(en, &sub_p));
            pula_newlines(&sub_p);
            if (!checa(&sub_p, T_EOF)) erro_fonte(en, "E1008", TRECHO(i, i + 1), "só uma expressão é aceita entre '{' e '}'");
            for (size_t j = i; j < fim; j++) if (bruto[j] == '\n') { linha++; comeco = j + 1; coluna = 0; }
            xfree(en, sub);
            i = fim;
            continue;
        }
        lit[lit_len++] = c;
    }
    xfree(en, lit);
    return n;
#undef TRECHO
}

/* 'tarefa f(x)' como valor: vai até o fim da chamada, e em 'tarefa f() == t' a comparação fica de fora */
static Node *parse_tarefa_valor(Enlace *en, Parser *p) {
    Node *n = node_new(en, ND_TASK, avanca(p)->onde);
    n->a = parse_postfixa(en, p);
    if (n->a->tipo != ND_CALL && n->a->tipo != ND_PROPAGATE)   /* o '?' é recusado pelo checador, com a explicação dele */
        erro_fonte(en, "E2016", n->a->onde, "para guardar uma tarefa, 'tarefa' precisa de uma chamada, como em 'tarefa f(x)'");
    return n;
}
static Node *parse_primaria(Enlace *en, Parser *p) {
    Token *t = pk(p);
    if (checa(p, T_INT)) {
        avanca(p);
        Node *n = node_new(en, ND_LIT_INT, t->onde); errno = 0; n->ival = strtoll(t->texto, NULL, 10);
        if (errno == ERANGE) erro_fonte(en, "E1009", t->onde, "número grande demais para inteiro64: %s", t->texto);
        return n;
    }
    if (checa(p, T_DEC)) {
        avanca(p);
        Node *n = node_new(en, ND_LIT_DEC, t->onde); if (dec_ler(t->texto, &n->dec) != 1) erro_fonte(en, "E1010", t->onde, "número com mais de %d dígitos: %s", DEC_DIGITOS, t->texto);
        return n;
    }
    if (checa(p, T_STR)) { avanca(p); return parse_texto_interpolado(en, t->texto, t->onde); }
    if (checa(p, T_VERDADEIRO)) { avanca(p); Node *n = node_new(en, ND_LIT_BOOL, t->onde); n->bval = 1; return n; }
    if (checa(p, T_FALSO)) { avanca(p); Node *n = node_new(en, ND_LIT_BOOL, t->onde); n->bval = 0; return n; }
    if (checa(p, T_ABRE_P)) {
        avanca(p);
        Node *e = parse_expressao(en, p);
        espera(en, p, T_FECHA_P, "')'");
        return e;
    }
    if (checa(p, T_ABRE_C)) {
        avanca(p);
        Node *n = node_new(en, ND_LIST_LIT, t->onde);
        if (!checa(p, T_FECHA_C)) {
            list_add(en, &n->list, &n->list_len, parse_expressao(en, p));
            while (checa(p, T_VIRGULA)) { avanca(p); list_add(en, &n->list, &n->list_len, parse_expressao(en, p)); }
        }
        espera(en, p, T_FECHA_C, "']'");
        return n;
    }
    if (checa(p, T_IDENT)) {
        avanca(p);
        Node *n = node_new(en, ND_IDENT, t->onde);
        n->str = xstrdup(en, t->texto);
        return n;
    }
    if (checa(p, T_FUNC)) return parse_func_lit(en, p);
    if (checa(p, T_TAREFA)) return parse_tarefa_valor(en, p);
    erro_fonte(en, "E2005", t->onde, "expressão inesperada");
}

/* um argumento de chamada: 'nome: expr' (nomeado) ou 'expr' (posicional). 'n->names[i]'
   fica paralelo a 'n->list[i]' — NULL quando o argumento é posicional. */
static void parse_argumento_chamada(Enlace *en, Parser *p, Node *n) {
    if (n->list_len >= MAX_ARGUMENTOS) erro_fonte(en, "E2006", pk(p)->onde, "chamada com mais de %d argumentos", MAX_ARGUMENTOS);
    char *nome = NULL;
    Lugar onde = pk(p)->onde;
    if (checa(p, T_IDENT) && p->t[p->pos + 1].tipo == T_DOISPONTOS) {
        nome = xstrdup(en, pk(p)->texto);
        avanca(p); avanca(p); /* nome ':' */
    }
    list_add(en, &n->list, &n->list_len, parse_expressao(en, p));
    n->names = xrealloc(en, n->names, n->list_len * sizeof(char *));
    n->names[n->list_len - 1] = nome;
    n->names_onde = xrealloc(en, n->names_onde, n->list_len * sizeof(Lugar));
    n->names_onde[n->list_len - 1] = onde;
}

static Node *parse_postfixa(Enlace *en, Parser *p) {
    Node *expr = parse_primaria(en, p);
    for (;;) {
        if (checa(p, T_ABRE_P)) {
            Lugar l = pk(p)->onde; avanca(p);
            Node *n = node_new(en, ND_CALL, expr->tipo == ND_IDENT || expr->tipo == ND_FIELD ? expr->onde : l);
            n->a = expr;
            if (!checa(p, T_FECHA_P)) {
                parse_argumento_chamada(en, p, n);
                while (checa(p, T_VIRGULA)) { avanca(p); parse_argumento_chamada(en, p, n); }
            }
            espera(en, p, T_FECHA_P, "')'");
            expr = n;
        } else if (checa(p, T_PONTO)) {
            avanca(p);
            Token *campo = espera(en, p, T_IDENT, "nome de campo");
            Node *n = node_new(en, ND_FIELD, campo->onde);   /* 'apelido.nome' é resolvido em parse_programa */
            n->a = expr;
            n->str = xstrdup(en, campo->texto);
            expr = n;
        } else if (checa(p, T_ABRE_C)) {
            /* índice único 'lista[i]' ou slice 'lista[ini:fim]' (qualquer um dos dois lados
               do ':' pode faltar: 'lista[:fim]', 'lista[ini:]', 'lista[:]') */
            Lugar l = pk(p)->onde; avanca(p);
            Node *ini = NULL, *fim = NULL;
            int eh_slice = 0;
            if (!checa(p, T_DOISPONTOS)) ini = parse_expressao(en, p);
            if (checa(p, T_DOISPONTOS)) {
                eh_slice = 1;
                avanca(p);
                if (!checa(p, T_FECHA_C)) fim = parse_expressao(en, p);
            }
            espera(en, p, T_FECHA_C, "']'");
            if (eh_slice) {
                Node *n = node_new(en, ND_SLICE, l);
                n->a = expr;
                n->b = ini;
                if (fim) list_add(en, &n->list, &n->list_len, fim);
                expr = n;
            } else {
                Node *n = node_new(en, ND_INDEX, l);
                n->a = expr;
                n->b = ini;
                expr = n;
            }
        } else if (checa(p, T_INTERR)) {
            Lugar l = pk(p)->onde; avanca(p);
            Node *n = node_new(en, ND_PROPAGATE, l);
            n->a = expr;
            expr = n;
        } else break;
    }
    return expr;
}

Node *parse(Enlace *en, Tokens toks) {
    Parser p = { toks.itens, toks.len, 0 };
    return parse_programa(en, &p);
}
