/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* 'importar': junta à árvore do programa as declarações de outro arquivo, com os nomes trocados. */

#include "enlace.h"

/* ---- 'importar "caminho.enlace" como apelido' ----
   Resolve, lexa e parseia o arquivo importado IMEDIATAMENTE (recursivo — o próprio arquivo
   importado pode ter seus próprios 'importar'), e funde as declarações de topo dele na lista
   do programa atual, renomeadas com prefixo "apelido." (funções e tipos ficam
   "apelido.nome"; métodos mantêm o nome original mas têm 'dono' prefixado, pra dispatch
   'instancia.metodo()' continuar batendo quando a instância foi construída via
   'apelido.Tipo(...)'). O caminho parte da pasta do arquivo que importa (caminho_importado).
   Já os arquivos que o programa lê e grava partem do diretório de trabalho do processo.

   Cada OCORRÊNCIA de 'importar' faz sua própria mescla independente, mesmo que o mesmo
   arquivo já tenha sido importado em outro lugar do programa — de propósito: se B e C
   importam "base.enlace" cada um com seu próprio apelido, cada um precisa da SUA PRÓPRIA
   cópia renomeada consistentemente (a de B vira "b.base.X", a de C vira "c.base.X"); tentar
   compartilhar uma única cópia entre os dois exigiria rastrear qual prefixo "canônico" cada
   símbolo recebeu na primeira vez que foi mesclado, o que so vale a pena numa resolução de
   módulo de verdade, não nessa versão simples. O preço é reimportações repetidas do mesmo
   caminho não serem deduplicadas (só reparseia de novo) e, num "diamante" de verdade (B e C
   deveriam enxergar o MESMO tipo de A), os tipos de cada cópia não são intercambiáveis — ver
   LINGUAGEM.md. Pilha de importação em andamento detecta CICLO de verdade (A importa B
   importa A), que é sempre um erro em qualquer estratégia de cache.

   Um módulo não enxerga os nomes de quem o importa (D63): ver Renomeacao e visivel(). */
void pilha_importacao_push(Enlace *en, const char *caminho) {
    CRESCER(en->pilha_importacao, en->n_pilha_importacao, en->cap_pilha_importacao);
    en->pilha_importacao[en->n_pilha_importacao++] = xstrdup(en, caminho);
}

static int eh_separador(char c) {
#ifdef _WIN32
    if (c == '\\') return 1;
#endif
    return c == '/';
}
/* Posição, no caminho, do que vem depois da raiz ("/", "C:/", "//servidor"); 0 se for relativo. */
static size_t tamanho_raiz(const char *c) {
    size_t n = 0;
#ifdef _WIN32
    if (isalpha((unsigned char)c[0]) && c[1] == ':') n = 2;
    if (n == 0 && eh_separador(c[0]) && eh_separador(c[1])) return 2;
#endif
    return eh_separador(c[n]) ? n + 1 : n;
}
/* Tira "." e "..", no próprio texto. Sem isso, o mesmo arquivo teria vários nomes, e uma importação
   em círculo passando por "../" nunca seria reconhecida. */
void normalizar_caminho(char *c) {
    size_t raiz = tamanho_raiz(c);
    for (size_t i = 0; i < raiz; i++) if (eh_separador(c[i])) c[i] = '/';
    char *base = c + raiz, *dst = base, *src = base;
    while (*src) {
        while (eh_separador(*src)) src++;
        char *ini = src;
        while (*src && !eh_separador(*src)) src++;
        size_t n = (size_t)(src - ini);
        if (n == 0 || (n == 1 && ini[0] == '.')) continue;
        if (n == 2 && ini[0] == '.' && ini[1] == '.') {
            char *ult = dst;
            while (ult > base && ult[-1] != '/') ult--;
            int sobe = dst > base && !(dst - ult == 2 && ult[0] == '.' && ult[1] == '.');
            if (sobe) { dst = ult > base ? ult - 1 : base; continue; }
            if (raiz) continue;   /* acima da raiz não há nada */
        }
        if (dst > base) *dst++ = '/';
        memmove(dst, ini, n);
        dst += n;
    }
    *dst = 0;
}
/* Onde está o arquivo pedido por um 'importar' escrito em 'de'. */
static char *caminho_importado(Enlace *en, const char *de, const char *caminho) {
    size_t pasta = tamanho_raiz(de);
    for (size_t i = pasta; de[i]; i++) if (eh_separador(de[i])) pasta = i + 1;
    if (tamanho_raiz(caminho)) pasta = 0;
    size_t tam = pasta + strlen(caminho) + 1;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%.*s%s", (int)pasta, de, caminho);
    normalizar_caminho(r);
    return r;
}

/* 'arquivo': o que o apelido representa, ou -1 se não pôde ser lido */
void registrar_apelido(Enlace *en, const Token *apelido, int arquivo) {
    CRESCER(en->aliases_importados, en->n_aliases_importados, en->cap_aliases_importados);
    CRESCER(en->simbolos_aliases, en->n_aliases_importados, en->cap_simbolos_aliases);
    int s = en->simbolos_aliases[en->n_aliases_importados] = criar_simbolo(en, "modulo", apelido->texto, apelido->onde, 0);
    if (s) en->simbolos[s - 1].modulo = arquivo;
    en->aliases_importados[en->n_aliases_importados++] = xstrdup(en, apelido->texto);
}
void usar_apelido(Enlace *en, const char *nome, Lugar onde) {
    for (int i = en->inicio_aliases; i < en->n_aliases_importados; i++)
        if (strcmp(en->aliases_importados[i], nome) == 0) { usar_simbolo(en, en->simbolos_aliases[i], onde); return; }
}
int eh_alias_importado(Enlace *en, const char *nome) {
    for (int i = en->inicio_aliases; i < en->n_aliases_importados; i++) if (strcmp(en->aliases_importados[i], nome) == 0) return 1;
    return 0;
}
char *nome_qualificado(Enlace *en, const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 2;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%s.%s", apelido, nome);
    return r;
}

static char *nome_privado(Enlace *en, const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 3;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%s::%s", apelido, nome);
    return r;
}
static const char *nome_novo(const Renomeacao *r, const char *nome) {
    for (int i = 0; i < r->n; i++) if (strcmp(r->de[i], nome) == 0) return r->para[i];
    return NULL;
}
static int composto(const char *nome) { return strpbrk(nome, ".:") != NULL; }
static void trocar_nome(Enlace *en, char **nome, const Renomeacao *r) {
    if (!*nome || (r->so_compostos && !composto(*nome))) return;
    const char *novo = nome_novo(r, *nome);
    char *outro = novo ? xstrdup(en, novo) : r->apelido && composto(*nome) ? nome_qualificado(en, r->apelido, *nome) : NULL;
    if (outro) { xfree(en, *nome); *nome = outro; }
}
/* um nome que não foi encontrado, como está no código: sem os apelidos que a junção pôs na frente */
const char *como_escrito(const char *nome) {
    const char *p = strrchr(nome, '.');
    if (!p) return strncmp(nome, "::", 2) == 0 ? nome + 2 : nome;
    while (p > nome && p[-1] != '.' && p[-1] != ':') p--;
    return p;
}
/* troca, num Tipo e nos seus parâmetros, os nomes do arquivo importado pelos novos */
static void renomear_tipo(Enlace *en, Tipo *t, const Renomeacao *r) {
    if (!t) return;
    passo(en, NULL);
    if (t->base == TB_NOMEADO) trocar_nome(en, &t->nome, r);
    for (int i = 0; i < t->n_args; i++) renomear_tipo(en, t->args[i], r);
}

static void sombra_push(Enlace *en, char *nome) { CRESCER(en->sombras, en->n_sombras, en->cap_sombras); en->sombras[en->n_sombras++] = nome; }
static int eh_sombra(Enlace *en, const char *nome) {
    for (int i = en->n_sombras - 1; i >= 0; i--) if (strcmp(en->sombras[i], nome) == 0) return 1;
    return 0;
}
static void sombras_do_padrao(Enlace *en, Node *pat) {
    if (pat->tipo == ND_PAT_BIND) sombra_push(en, pat->str);
    for (int i = 0; i < pat->list_len; i++) sombras_do_padrao(en, pat->list[i]);
}
static void renomear_lista(Enlace *en, Node **itens, int len, const Renomeacao *r) {
    for (int i = 0; i < len; i++) renomear_nos(en, itens[i], r);
}
/* mesma troca no código, respeitando o escopo das variáveis locais */
void renomear_nos(Enlace *en, Node *n, const Renomeacao *r) {
    if (!n) return;
    passo(en, NULL);
    checar_aninhamento(en, n->onde);
    int marca = en->n_sombras;
    renomear_tipo(en, n->tipo1, r);
    for (int i = 0; i < n->tipos_lista_len; i++) renomear_tipo(en, n->tipos_lista[i], r);
    for (int i = 0; i < n->n_genericos; i++) renomear_tipo(en, n->exigencias[i], r);
    switch (n->tipo) {
        case ND_IDENT:
            if (!eh_tag_construtora(n->str) && !eh_sombra(en, n->str)) trocar_nome(en, &n->str, r);
            return;
        case ND_FIELD:
            /* 'apelido.nome' vira um identificador só, "apelido.nome", e segue o despacho de
               função e de tipo que já existe: o apelido não é um valor em tempo de execução.
               Uma variável local com o nome do apelido o esconde. */
            if (r->apelidos && n->a->tipo == ND_IDENT && eh_alias_importado(en, n->a->str) && !eh_sombra(en, n->a->str)) {
                usar_apelido(en, n->a->str, n->a->onde);
                char *q = nome_qualificado(en, n->a->str, n->str);
                xfree(en, n->str);
                n->str = q;
                n->tipo = ND_IDENT;
                n->a = NULL;
                return;
            }
            renomear_nos(en, n->a, r);
            break;
        case ND_FUNC_DECL: case ND_FUNC_LIT:
            for (int i = 0; i < n->names_len; i++) {
                if (n->defaults) renomear_nos(en, n->defaults[i], r);
                sombra_push(en, n->names[i]);
            }
            renomear_lista(en, n->list, n->list_len, r);
            break;
        case ND_VAR_DECL:
            renomear_nos(en, n->a, r);
            sombra_push(en, n->str);   /* vale até o fim do bloco que contém a declaração */
            for (int i = 1; i < n->names_len; i++) sombra_push(en, n->names[i]);
            return;
        case ND_FOREACH:
            renomear_nos(en, n->a, r);
            sombra_push(en, n->str);
            renomear_lista(en, n->list, n->list_len, r);
            break;
        case ND_TRY:
            renomear_lista(en, n->list, n->list_len, r);
            en->n_sombras = marca;
            sombra_push(en, n->str);
            renomear_lista(en, n->b->list, n->b->list_len, r);
            break;
        case ND_MATCH_CASE:
            sombras_do_padrao(en, n->a);
            renomear_nos(en, n->b, r);
            renomear_lista(en, n->list, n->list_len, r);
            break;
        case ND_IF:
            renomear_nos(en, n->a, r);
            renomear_lista(en, n->list, n->list_len, r);
            en->n_sombras = marca;
            renomear_nos(en, n->b, r);
            break;
        default:
            renomear_nos(en, n->a, r);
            renomear_nos(en, n->b, r);
            renomear_lista(en, n->list, n->list_len, r);
            break;
    }
    en->n_sombras = marca;
}

void mesclar_importado(Enlace *en, Node *prog, const char *pedido, const Token *tok_apelido, Lugar onde) {
    const char *apelido = tok_apelido->texto;
    const char *de = en->pilha_importacao[en->n_pilha_importacao - 1];
    char *caminho = caminho_importado(en, de, pedido);
    for (int i = 0; i < en->n_pilha_importacao; i++)
        if (strcmp(en->pilha_importacao[i], caminho) == 0) erro_arquivo(en, "E6001", onde, "importação cíclica envolvendo '%s'", caminho);
    char *fonte = ler_arquivo(en, caminho, onde);
    pilha_importacao_push(en, caminho);
    int arquivo_de_quem_importa = en->arquivo_atual;
    int arquivo = en->arquivo_atual = registrar_arquivo(en, caminho);
    xfree(en, caminho);
    conferir_utf8(en, fonte);
    Tokens toks = lexar(en, fonte, 1, 0, 0);
    xfree(en, fonte);
    int inicio_de_quem_importa = en->inicio_aliases;
    en->inicio_aliases = en->n_aliases_importados;
    Node *sub = parse(en, toks);
    while (en->n_aliases_importados > en->inicio_aliases) xfree(en, en->aliases_importados[--en->n_aliases_importados]);
    en->inicio_aliases = inicio_de_quem_importa;
    en->arquivo_atual = arquivo_de_quem_importa;
    registrar_apelido(en, tok_apelido, arquivo);
    en->n_pilha_importacao--;

    /* métodos ficam de fora: são acessados pela instância, nunca por nome livre. Os nomes são
       cópias, porque o laço seguinte troca os originais. */
    Renomeacao r = { .apelido = apelido };
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) continue;
        CRESCER(r.de, r.n, r.cap_de);
        CRESCER(r.para, r.n, r.cap_para);
        r.de[r.n] = xstrdup(en, d->str);
        r.para[r.n++] = d->bval ? nome_privado(en, apelido, d->str) : nome_qualificado(en, apelido, d->str);
    }
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        r.so_compostos = d->arquivo != arquivo;
        renomear_nos(en, d, &r);
        if (d->tipo == ND_FUNC_DECL && d->dono) trocar_nome(en, &d->dono, &r);
        else trocar_nome(en, &d->str, &r);
        list_add(en, &prog->list, &prog->list_len, d);
    }
    for (int i = 0; i < r.n; i++) { xfree(en, r.de[i]); xfree(en, r.para[i]); }
    xfree(en, r.de); xfree(en, r.para);
}

/* Uma função ou um tipo do programa com nome de função embutida vale só no arquivo dele. O resto do programa passa a chamar a
   embutida de "::nome", que não pode ser escrito no código. Quase sempre não há nenhum, e nada muda. */
void separar_embutidas(Enlace *en, Node *programa) {
    Renomeacao r = {0};
    for (int i = 0; i < programa->list_len; i++) {
        Node *d = programa->list[i];
        if (d->arquivo || !d->str || (d->tipo == ND_FUNC_DECL && d->dono) || !achar_builtin(d->str)) continue;
        CRESCER(r.de, r.n, r.cap_de);
        CRESCER(r.para, r.n, r.cap_para);
        r.de[r.n] = xstrdup(en, d->str);
        r.para[r.n++] = nome_privado(en, "", d->str);
        Value f = {0}; f.tipo = V_BUILTIN; f.builtin = achar_builtin(d->str)->fn;
        env_definir(en, en->globais, r.para[r.n - 1], f);
    }
    for (int i = 0; r.n && i < programa->list_len; i++) if (programa->list[i]->arquivo) renomear_nos(en, programa->list[i], &r);
    for (int i = 0; i < r.n; i++) { xfree(en, r.de[i]); xfree(en, r.para[i]); }
    xfree(en, r.de); xfree(en, r.para);
}
