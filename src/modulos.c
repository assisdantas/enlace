/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* 'importar': junta à árvore do programa as declarações de outro arquivo, com os nomes trocados. */

#include "enlace.h"

/* ---- 'importar "caminho.enlace" como apelido' ----
   Lê e junta o arquivo importado imediatamente, e ele pode ter os próprios 'importar'. As declarações dele entram uma vez na lista do
   programa, com um nome interno (ver Renomeacao); métodos mantêm o nome, e têm o do 'dono' trocado.

   Um módulo é reconhecido pelo caminho real do arquivo, dentro desta instância, e lido uma vez só. O caminho pedido parte da pasta do
   arquivo que importa: a real, se for um módulo; a que quem executa escreveu, se for o programa. Já os arquivos que o programa lê e grava
   partem do diretório de trabalho do processo.

   Um módulo não enxerga os nomes de quem o importa (D63): ver Renomeacao e visivel(). */
void pilha_importacao_push(Enlace *en, int arquivo) {
    CRESCER(en->pilha_importacao, en->n_pilha_importacao, en->cap_pilha_importacao);
    en->pilha_importacao[en->n_pilha_importacao++] = arquivo;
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
/* quanto do caminho é a pasta, com a barra */
static size_t tamanho_pasta(const char *c) {
    size_t pasta = tamanho_raiz(c);
    for (size_t i = pasta; c[i]; i++) if (eh_separador(c[i])) pasta = i + 1;
    return pasta;
}
/* Onde está o arquivo pedido por um 'importar' escrito em 'de'. */
static char *caminho_importado(Enlace *en, const char *de, const char *caminho) {
    size_t pasta = tamanho_pasta(de);
    if (tamanho_raiz(caminho)) pasta = 0;
    size_t tam = pasta + strlen(caminho) + 1;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%.*s%s", (int)pasta, de, caminho);
    normalizar_caminho(r);
    return r;
}

/* ---------------- como um arquivo é mostrado ----------------
   A partir da pasta do programa, como quem executa a escreveu: não depende de quem importa, nem da ordem. */

/* o caminho de 'real' a partir de 'pasta', os dois limpos; NULL se não houver. '*sobe' = quantas pastas acima */
static char *caminho_relativo(Enlace *en, const char *pasta, const char *real, int *sobe) {
    size_t raiz = tamanho_raiz(pasta), comum = 0, i = 0;
    if (raiz == 2 && pasta[1] == '/')   /* "//servidor/pasta/": dali para cima não há caminho */
        for (int barras = 0; pasta[raiz] && barras < 2; raiz++) barras += pasta[raiz] == '/';
    for (; pasta[i] && pasta[i] == real[i]; i++) if (pasta[i] == '/') comum = i + 1;
    if (!pasta[i] && real[i] == '/') comum = i + 1;
    if (comum < raiz || comum == 0) return NULL;
    *sobe = 0;
    if (comum <= strlen(pasta)) for (const char *c = pasta + comum; *c; c++) *sobe += c == pasta + comum || (*c == '/' && c[1]);
    size_t tam = 3 * (size_t)*sobe + strlen(real + comum) + 1;
    char *r = xmalloc(en, tam);
    for (int k = 0; k < *sobe; k++) memcpy(r + 3 * k, "../", 3);
    strcpy(r + 3 * *sobe, real + comum);
    return r;
}
static int mesmo_texto(const char *a, const char *b) {
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}
/* o fim de cada caminho que não tem relativo, o bastante para não haver dois iguais */
static void mostrar_finais(Enlace *en, int nas_mensagens) {
    for (int i = 1; i < en->n_arquivos; i++) {
        if (!en->arquivos[i].sem_relativo) continue;
        char *este = caminho_limpo(en, en->arquivos[i].real), *fim = este + strlen(este);
        size_t repete = 1;
        while (repete && fim > este) {
            while (fim > este && *--fim != '/') { }
            size_t n = strlen(fim);
            repete = 0;
            for (int k = 0; k < en->n_arquivos; k++) {
                if (k == i || !en->arquivos[k].real) continue;
                char *outro = caminho_limpo(en, en->arquivos[k].real);
                size_t m = strlen(outro);
                repete |= m >= n && strcmp(outro + m - n, fim) == 0;
                xfree(en, outro);
            }
        }
        fim += *fim == '/';
        char **textos[] = { &en->arquivos[i].relativo, &en->arquivos[i].caminho };
        for (int k = 0; k <= nas_mensagens; k++) { char *novo = xstrdup(en, fim); xfree(en, *textos[k]); *textos[k] = novo; }
        xfree(en, este);
    }
}
/* Põe um módulo no registro. Um editor precisa de um caminho que possa abrir; uma mensagem nunca tem um caminho inteiro que quem executa não
   tenha escrito. */
static int registrar_modulo(Enlace *en, char *real) {
    const char *programa = en->arquivos[0].caminho;
    char *dada = xstrndup(en, programa, tamanho_pasta(programa));
    int negado, sobe = 0, editor = en->modo == VERIFICAR_JSON || en->modo == ANALISAR;
    if (!en->pasta_do_programa) {
        char *pasta = identificar_arquivo(en, *dada ? dada : ".", 1, &negado);
        en->pasta_do_programa = pasta ? caminho_limpo(en, pasta) : xstrdup(en, "");
        xfree(en, pasta);
    }
    char *limpo = caminho_limpo(en, real), *relativo = caminho_relativo(en, en->pasta_do_programa, limpo, &sobe), *mostrado = relativo;
    int por_texto = !sobe;   /* "..", se a pasta dada for um atalho, levaria a outro lugar */
    if (relativo && sobe) {
        char *inteira = caminho_inteiro(en, *dada ? dada : ".");
        if (inteira) { normalizar_caminho(inteira); por_texto = mesmo_texto(inteira, en->pasta_do_programa); }
        xfree(en, inteira);
    }
    if (relativo && por_texto) mostrado = caminho_importado(en, dada, relativo);
    else if (!relativo || editor) mostrado = xstrdup(en, limpo);
    if (mostrado == relativo) mostrado = xstrdup(en, relativo);
    int arquivo = registrar_arquivo(en, mostrado, real);
    en->arquivos[arquivo].relativo = relativo;
    en->arquivos[arquivo].sem_relativo = !relativo;
    xfree(en, limpo); xfree(en, dada);
    mostrar_finais(en, !editor);
    return arquivo;
}

/* 'arquivo': o que o apelido representa, ou -1 se não pôde ser lido */
void registrar_apelido(Enlace *en, const Token *apelido, int arquivo) {
    int s = criar_simbolo(en, "modulo", apelido->texto, apelido->onde, 0);
    if (s) en->simbolos[s - 1].modulo = arquivo;
    char *nome = xstrdup(en, apelido->texto);
    Arquivo *de = &en->arquivos[en->arquivo_atual];
    CRESCER(de->apelidos, de->n_apelidos, de->cap_apelidos);
    de->apelidos[de->n_apelidos++] = (Apelido){ nome, arquivo, s };
}
/* o apelido escrito em 'arquivo' com as 'n' primeiras letras de 'nome', ou NULL */
const Apelido *achar_apelido(Enlace *en, int arquivo, const char *nome, size_t n) {
    const Arquivo *a = &en->arquivos[arquivo];
    for (int i = 0; i < a->n_apelidos; i++) if (strncmp(a->apelidos[i].nome, nome, n) == 0 && !a->apelidos[i].nome[n]) return &a->apelidos[i];
    return NULL;
}
void usar_apelido(Enlace *en, const char *nome, Lugar onde) {
    const Apelido *a = achar_apelido(en, en->arquivo_atual, nome, strlen(nome));
    if (a) usar_simbolo(en, a->simbolo, onde);
}
int eh_alias_importado(Enlace *en, const char *nome) { return achar_apelido(en, en->arquivo_atual, nome, strlen(nome)) != NULL; }

/* de um nome interno, o que está escrito na declaração */
const char *nome_simples(const char *nome) {
    const char *p = strrchr(nome, *nome >= '0' && *nome <= '9' ? strchr(nome, '.') ? '.' : ':' : 0);
    return p && *p ? p + 1 : nome;
}
/* o nome interno do que 'modulo' declara, sem ser 'privado', como 'nome'; NULL se não houver */
static const char *nome_publico(Enlace *en, int modulo, const char *nome) {
    passo(en, NULL);
    for (int i = 0; modulo >= 0 && i < en->arquivos[modulo].n_decls; i++) {
        const Node *d = en->arquivos[modulo].decls[i];
        if (!d->bval && strcmp(nome_simples(d->str), nome) == 0) return d->str;
    }
    return NULL;
}
static char *juntar_nomes(Enlace *en, const char *antes, const char *entre, const char *nome) {
    size_t tam = strlen(antes) + strlen(entre) + strlen(nome) + 1;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%s%s%s", antes, entre, nome);
    return r;
}
/* O nome interno de 'apelido.nome', escrito no arquivo atual. O que não existe fica como foi escrito, e ninguém o encontra. */
char *nome_de_modulo(Enlace *en, const char *apelido, const char *nome) {
    const Apelido *a = achar_apelido(en, en->arquivo_atual, apelido, strlen(apelido));
    const char *interno = a ? nome_publico(en, a->modulo, nome) : NULL;
    return interno ? xstrdup(en, interno) : juntar_nomes(en, apelido, ".", nome);
}
/* O mesmo para um caminho a partir do programa, com qualquer número de apelidos. Cada um é procurado no arquivo em que foi escrito.
   Não pede memória. NULL se não houver; um nome sem apelido é o próprio nome. */
const char *nome_por_caminho(Enlace *en, const char *caminho) {
    int arquivo = 0;
    const char *ponto = strchr(caminho, '.');
    if (!ponto) return strchr(caminho, ':') ? NULL : caminho;
    for (; ponto; caminho = ponto + 1, ponto = strchr(caminho, '.')) {
        const Apelido *a = achar_apelido(en, arquivo, caminho, (size_t)(ponto - caminho));
        if (!a || a->modulo < 0) return NULL;
        arquivo = a->modulo;
    }
    return nome_publico(en, arquivo, caminho);
}
/* O contrário: os apelidos que levam do programa ao módulo 'destino', como "vendas.p". De todos os caminhos, o que tem menos apelidos e,
   entre esses, o primeiro na ordem dos bytes. Como '.' vem antes de tudo que um apelido pode ter, o melhor caminho até um arquivo é
   sempre a continuação do melhor até quem o importa. */
const char *caminho_ate(Enlace *en, int destino) {
    char **achados = &en->arquivos[destino].endereco;
    if (*achados || !destino) return *achados;
    size_t tam = (size_t)en->n_arquivos;
    char **melhor = xmalloc(en, tam * sizeof *melhor);
    int *nivel = xmalloc(en, tam * sizeof *nivel);
    for (int i = 0; i < en->n_arquivos; i++) { melhor[i] = NULL; nivel[i] = i ? en->n_arquivos : 0; }
    for (int n = 1; n < en->n_arquivos && !melhor[destino]; n++)
        for (int i = 0; i < en->n_arquivos; i++)
            for (int k = 0; nivel[i] == n - 1 && k < en->arquivos[i].n_apelidos; k++) {
                const Apelido *a = &en->arquivos[i].apelidos[k];
                if (a->modulo < 0 || nivel[a->modulo] < n) continue;
                char *este = juntar_nomes(en, melhor[i] ? melhor[i] : "", melhor[i] ? "." : "", a->nome), **ate = &melhor[a->modulo];
                nivel[a->modulo] = n;
                if (*ate && strcmp(*ate, este) <= 0) { xfree(en, este); continue; }
                xfree(en, *ate);
                *ate = este;
            }
    *achados = melhor[destino];
    for (int i = 0; i < en->n_arquivos; i++) if (i != destino) xfree(en, melhor[i]);
    xfree(en, melhor); xfree(en, nivel);
    return *achados;
}

/* O arquivo que declara o tipo, se o programa tiver outro com o mesmo nome; senão, NULL. 'nome' é o interno. */
const char *arquivo_do_tipo(Enlace *en, const char *nome) {
    const char *simples = nome_simples(nome);
    const Node *este = NULL;
    int outros = 0;
    for (int i = 0; i < en->n_decls_tipos; i++) {
        const Node *d = en->decls_tipos[i];
        if (strcmp(d->str, nome) == 0) este = d;
        else outros |= strcmp(nome_simples(d->str), simples) == 0;
    }
    return este && outros ? en->arquivos[este->arquivo].relativo : NULL;
}
/* lugar para um texto curto, que vale até ser reaproveitado, TEXTOS_DE_TIPO vezes depois */
char *texto_de_tipo(Enlace *en) { return en->textos_tipo[en->vez_texto_tipo = (en->vez_texto_tipo + 1) % TEXTOS_DE_TIPO]; }
/* O nome de uma declaração, como as mensagens o mostram: "Produto" ou, se houver outro tipo com esse nome, "Produto (comum/produto.enlace)" */
const char *nome_mostrado(Enlace *en, const char *nome) {
    const char *arquivo = arquivo_do_tipo(en, nome);
    if (!arquivo) return nome_simples(nome);
    char *texto = texto_de_tipo(en);
    snprintf(texto, TAM_NOME_TIPO, "%s (%s)", nome_simples(nome), arquivo);
    return texto;
}

static const char *nome_novo(const Renomeacao *r, const char *nome) {
    for (int i = 0; i < r->n; i++) if (strcmp(r->de[i], nome) == 0) return r->para[i];
    return NULL;
}
static void trocar_nome(Enlace *en, char **nome, const Renomeacao *r) {
    const char *novo = *nome ? nome_novo(r, *nome) : NULL;
    if (novo) { char *outro = xstrdup(en, novo); xfree(en, *nome); *nome = outro; }
}
/* um nome que não foi encontrado, como está no código */
const char *como_escrito(const char *nome) { return strncmp(nome, "::", 2) == 0 ? nome + 2 : nome_simples(nome); }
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
            /* 'apelido.nome' vira um identificador só, com o nome interno, e segue o despacho de
               função e de tipo que já existe: o apelido não é um valor em tempo de execução.
               Uma variável local com o nome do apelido o esconde. */
            if (r->apelidos && n->a->tipo == ND_IDENT && eh_alias_importado(en, n->a->str) && !eh_sombra(en, n->a->str)) {
                usar_apelido(en, n->a->str, n->a->onde);
                char *q = nome_de_modulo(en, n->a->str, n->str);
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

/* O arquivo pedido por um 'importar': o que já está no registro, ou um novo, lido agora em '*fonte'. */
static int achar_ou_ler_modulo(Enlace *en, const char *pedido, Lugar onde, char **fonte) {
    const Arquivo *de = &en->arquivos[en->arquivo_atual];
    char *base = en->arquivo_atual ? caminho_limpo(en, de->real) : xstrdup(en, de->caminho);
    char *caminho = caminho_importado(en, base, pedido), *citado = caminho_importado(en, de->caminho, pedido);
    int negado, arquivo = 0;
    char *real = identificar_arquivo(en, caminho, 1, &negado);
    if (negado) erro_arquivo(en, "E6009", onde, "sem permissão para ler '%s'", citado);
    if (!real) erro_arquivo(en, "E6002", onde, "não foi possível abrir '%s'", citado);
    while (arquivo < en->n_arquivos && (!en->arquivos[arquivo].real || strcmp(en->arquivos[arquivo].real, real) != 0)) arquivo++;
    if (arquivo == en->n_arquivos) {
        const Aberto *aberto = achar_aberto(en, NULL, real);
        FILE *f = aberto ? NULL : abrir_modulo(en, real, &negado);
        if (negado) erro_arquivo(en, "E6009", onde, "sem permissão para ler '%s'", citado);
        *fonte = ler_fonte(en, aberto, f, citado, onde);
        registrar_modulo(en, real);
    } else xfree(en, real);
    xfree(en, base); xfree(en, caminho); xfree(en, citado);
    return arquivo;
}
/* Dá a cada declaração do módulo que acabou de ser lido o nome interno, e o troca em todo o código dele. */
static void dar_nomes_internos(Enlace *en, Node *modulo, int arquivo) {
    char numero[16];
    snprintf(numero, sizeof numero, "%d", arquivo);
    /* métodos ficam de fora: são acessados pela instância, nunca por nome livre. Os nomes são
       cópias, porque o laço seguinte troca os originais. */
    Renomeacao r = {0};
    Node **decls = NULL; int n = 0;
    for (int i = 0; i < modulo->list_len; i++) {
        Node *d = modulo->list[i];
        if (d->arquivo != arquivo || (d->tipo == ND_FUNC_DECL && d->dono)) continue;
        CRESCER(r.de, r.n, r.cap_de);
        CRESCER(r.para, r.n, r.cap_para);
        r.de[r.n] = xstrdup(en, d->str);
        r.para[r.n++] = juntar_nomes(en, numero, d->bval ? "::" : ".", d->str);
        list_add(en, &decls, &n, d);
    }
    for (int i = 0; i < modulo->list_len; i++) {
        Node *d = modulo->list[i];
        if (d->arquivo != arquivo) continue;   /* de um módulo que ele importa, e já pronto */
        renomear_nos(en, d, &r);
        trocar_nome(en, d->tipo == ND_FUNC_DECL && d->dono ? &d->dono : &d->str, &r);
    }
    en->arquivos[arquivo].decls = decls; en->arquivos[arquivo].n_decls = n;
    for (int i = 0; i < r.n; i++) { xfree(en, r.de[i]); xfree(en, r.para[i]); }
    xfree(en, r.de); xfree(en, r.para);
}
/* Põe em 'prog' as declarações do módulo, e as dos que ele importa, se ainda não estão no programa. */
void mesclar_importado(Enlace *en, Node *prog, const char *pedido, const Token *apelido, Lugar onde) {
    char *fonte = NULL;
    int arquivo = achar_ou_ler_modulo(en, pedido, onde, &fonte), de = en->arquivo_atual;
    for (int i = 0; i < en->n_pilha_importacao; i++)
        if (en->pilha_importacao[i] == arquivo) en->ha_ciclo = 1;
    CRESCER(en->importacoes, en->n_importacoes, en->cap_importacoes);
    en->importacoes[en->n_importacoes++] = (Importacao){ de, arquivo, onde };
    if (fonte) {
        pilha_importacao_push(en, arquivo);
        en->arquivo_atual = arquivo;
        conferir_utf8(en, fonte);
        Node *modulo = parse(en, lexar(en, fonte, 1, 0, 0));
        dar_nomes_internos(en, modulo, arquivo);
        for (int i = 0; i < modulo->list_len; i++) list_add(en, &prog->list, &prog->list_len, modulo->list[i]);
        en->arquivos[arquivo].pronto = 1;
        en->arquivo_atual = de;
        en->n_pilha_importacao--;
    }
    registrar_apelido(en, apelido, en->arquivos[arquivo].pronto ? arquivo : -1);   /* os erros de um que não ficou pronto já estão na lista */
}
/* Depois de ler tudo: cada 'importar' que faz parte de um círculo é um erro, qualquer que tenha sido lido primeiro. */
void acusar_ciclos(Enlace *en) {
    if (!en->ha_ciclo) return;
    int *alcanca = xmalloc(en, (size_t)en->n_arquivos * sizeof *alcanca), de_antes = en->arquivo_atual;
    for (int inicio = 0; inicio < en->n_arquivos; inicio++) {   /* os que se alcançam a partir de 'inicio' */
        int n = 1;
        alcanca[0] = inicio;
        for (int k = 0; k < n; k++)
            for (int i = 0; i < en->n_importacoes; i++) {
                int ja = en->importacoes[i].de != alcanca[k];
                passo(en, NULL);
                for (int j = 0; !ja && j < n; j++) ja = alcanca[j] == en->importacoes[i].para;
                if (!ja) alcanca[n++] = en->importacoes[i].para;
            }
        for (int i = 0; i < en->n_importacoes; i++)
            for (int k = 0; en->importacoes[i].para == inicio && k < n; k++) {
                if (en->importacoes[i].de != alcanca[k]) continue;
                en->arquivo_atual = alcanca[k];
                anotar_erro(en, "E6001", en->importacoes[i].onde, "importação cíclica envolvendo '%s'", en->arquivos[inicio].caminho);
            }
    }
    en->arquivo_atual = de_antes;
    xfree(en, alcanca);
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
        r.para[r.n++] = juntar_nomes(en, "::", "", d->str);
        Value f = {0}; f.tipo = V_BUILTIN; f.builtin = achar_builtin(d->str)->fn;
        env_definir(en, en->globais, r.para[r.n - 1], f);
    }
    for (int i = 0; r.n && i < programa->list_len; i++) if (programa->list[i]->arquivo) renomear_nos(en, programa->list[i], &r);
    for (int i = 0; i < r.n; i++) { xfree(en, r.de[i]); xfree(en, r.para[i]); }
    xfree(en, r.de); xfree(en, r.para);
}
