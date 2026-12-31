/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Memória da instância, erros anteriores à execução e leitura de arquivos. */

#include "enlace.h"

/* ---------------- o que sai da instância ---------------- */

/* Tudo que vai para a saída de erros. Também é usada quando a memória acabou: na biblioteca, se o texto não couber, a mensagem nova,
   que diz por que a instância terminou, toma o lugar das anteriores. */
static void escrever_erros_v(Enlace *en, const char *fmt, va_list ap) {
    if (en->erros) { vfprintf(en->erros, fmt, ap); return; }
    va_list medir;
    va_copy(medir, ap);
    int n = vsnprintf(NULL, 0, fmt, medir);
    va_end(medir);
    if (n < 0) return;
    if (en->tam_erros + (size_t)n + 1 > en->cap_erros) {
        size_t cap = (en->tam_erros + (size_t)n + 1) * 2;
        char *mais = realloc(en->texto_erros, cap);
        if (mais) { en->texto_erros = mais; en->cap_erros = cap; } else en->tam_erros = 0;
    }
    vsnprintf(en->texto_erros + en->tam_erros, en->cap_erros - en->tam_erros, fmt, ap);
    en->tam_erros += strlen(en->texto_erros + en->tam_erros);
}
void escrever_erros(Enlace *en, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt); escrever_erros_v(en, fmt, ap); va_end(ap);
}
/* na biblioteca, antes de cada chamada */
void limpar_textos(Enlace *en) {
    en->tam_saida = en->tam_erros = 0;
    if (en->texto_saida) en->texto_saida[0] = 0;
    en->texto_erros[0] = 0;
}
/* o que foi escrito, como a mensagem de um erro: sem o 'erro: ' da linha de comando nem a última quebra de linha */
const char *texto_dos_erros(Enlace *en) {
    if (en->tam_erros && en->texto_erros[en->tam_erros - 1] == '\n') en->texto_erros[--en->tam_erros] = 0;
    return en->texto_erros + (strncmp(en->texto_erros, "erro: ", 6) == 0 ? 6 : 0);
}

/* encerra por um motivo que não é defeito do programa conferido */
static _Noreturn void sem_memoria(Enlace *en) {
    escrever_erros(en, "erro: sem memória\n");
    encerrar(en, en->modo == EXECUTAR ? 1 : 2);
}
/* o programa passou de um limite dado por quem o executa, que 'tentar' não captura */
static _Noreturn void passou_do_limite(Enlace *en, const char *lugar, uint64_t limite, const char *unidade, const char *quando) {
    escrever_erros(en, "erro: %so programa passou do limite de %llu %s%s\n", lugar, (unsigned long long)limite, unidade, quando);
    encerrar(en, CODIGO_LIMITE);
}
static uint64_t relogio_ms(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
#endif
}
void aplicar_limites_de_uso(Enlace *en, const LimitesDeUso *l) {
    en->passos = INT64_MAX;
    if (!l) return;
    en->uso = *l;
    if (l->memoria_mb) en->antes_do_bloco = sizeof(Bloco);
    contar_tempo(en, 1);
}
/* começa a contar o tempo do limite, ou para, enquanto a instância não executa nada */
void contar_tempo(Enlace *en, int liga) {
    en->passos = INT64_MAX;
    if (liga && en->uso.segundos) { en->passos = PASSOS_ENTRE_CONFERENCIAS; en->acaba_em = relogio_ms() + en->uso.segundos * 1000; }
}
__attribute__((noinline)) void conferir_tempo(Enlace *en, const Node *n) {
    char lugar[1200] = "";
    if (!en->uso.segundos) { en->passos = INT64_MAX; return; }
    en->passos = PASSOS_ENTRE_CONFERENCIAS;
    if (relogio_ms() < en->acaba_em) return;
    if (!n && en->tarefa_atual) n = en->tarefa_atual->no_chamada;   /* a última chamada iniciada: perto o bastante */
    if (n) escrever_lugar(en, lugar, sizeof lugar, n->arquivo, n->onde.linha, "");
    passou_do_limite(en, lugar, en->uso.segundos, en->uso.segundos == 1 ? "segundo" : "segundos", en->carregando ? " ao carregar" : "");
}

static void ligar_bloco(Enlace *en, Bloco *b) {
    Bloco *cabeca = &en->blocos;
    b->ant = cabeca; b->prox = cabeca->prox;
    b->prox->ant = b; cabeca->prox = b;
}
static void desligar_bloco(Bloco *b) { b->ant->prox = b->prox; b->prox->ant = b->ant; }

/* Com limite de memória, o tamanho de cada bloco fica antes dele, para ser descontado quando for solto. É um caminho à parte:
   sem limite, nada disso é gasto. */
static size_t *medida(Enlace *en, Bloco *b) { return (size_t *)(void *)((char *)b - en->antes_do_bloco); }
/* muda para 'n' bytes o bloco 'b', ou cria um, se ele for NULL */
static __attribute__((noinline)) void *pedir_medido(Enlace *en, Bloco *b, size_t n) {
    size_t antigo = b ? *medida(en, b) : 0, total = n + sizeof(Bloco) + en->antes_do_bloco;
    if (total < n) sem_memoria(en);
    if (en->em_uso - antigo + total > en->uso.memoria_mb << 20) passou_do_limite(en, "", en->uso.memoria_mb, "MB de memória", "");
    if (b) desligar_bloco(b);
    char *p = b ? realloc(medida(en, b), total) : malloc(total);
    if (!p) { if (b) ligar_bloco(en, b); sem_memoria(en); }
    b = (Bloco *)(void *)(p + en->antes_do_bloco);
    *medida(en, b) = total;
    en->em_uso = en->em_uso - antigo + total;   /* em 32 bits, total - antigo daria a volta quando o bloco encolhe */
    en->alocado += n;
    ligar_bloco(en, b);
    return b + 1;
}
static __attribute__((noinline)) void soltar_medido(Enlace *en, Bloco *b) {
    en->em_uso -= *medida(en, b);
    desligar_bloco(b);
    free(medida(en, b));
}
void *xmalloc(Enlace *en, size_t n) {
    if (en->antes_do_bloco) return pedir_medido(en, NULL, n);
    Bloco *b = n > SIZE_MAX - sizeof(Bloco) ? NULL : malloc(sizeof(Bloco) + n);
    if (!b) sem_memoria(en);
    ligar_bloco(en, b);
    en->alocado += n;
    return b + 1;
}
/* espaço que quase não será ocupado, e por isso não conta para o limite */
void *xmalloc_pilha(Enlace *en, size_t n) {
    char *p = malloc(n + sizeof(Bloco) + en->antes_do_bloco);
    if (!p) sem_memoria(en);
    Bloco *b = (Bloco *)(void *)(p + en->antes_do_bloco);
    if (en->antes_do_bloco) *medida(en, b) = 0;
    ligar_bloco(en, b);
    return b + 1;
}
void xfree(Enlace *en, void *p) {
    if (!p) return;
    Bloco *b = (Bloco *)p - 1;
    if (en->antes_do_bloco) { soltar_medido(en, b); return; }
    desligar_bloco(b);
    free(b);
}
void *xrealloc(Enlace *en, void *p, size_t n) {
    if (!p) return xmalloc(en, n);
    Bloco *b = (Bloco *)p - 1;
    if (en->antes_do_bloco) return pedir_medido(en, b, n);
    desligar_bloco(b);
    Bloco *novo = n > SIZE_MAX - sizeof(Bloco) ? NULL : realloc(b, sizeof(Bloco) + n);
    ligar_bloco(en, novo ? novo : b);
    if (!novo) sem_memoria(en);
    en->alocado += n;
    return novo + 1;
}
char *xstrdup(Enlace *en, const char *s) {
    size_t n = strlen(s) + 1;
    char *p = xmalloc(en, n);
    memcpy(p, s, n);
    return p;
}
char *xstrndup(Enlace *en, const char *s, size_t n) {
    char *p = xmalloc(en, n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

_Noreturn void erro_fatal(Enlace *en, const char *fmt, ...) {
    va_list ap;
    escrever_erros(en, "erro: ");
    va_start(ap, fmt); escrever_erros_v(en, fmt, ap); va_end(ap);
    escrever_erros(en, "\n");
    encerrar(en, 1);
}

/* ---------------- diagnósticos ----------------
   Erros achados antes de executar: do lexador, do parser, dos módulos e do checador de tipos. Cada
   mensagem tem um código fixo, que ferramentas podem guardar: E1 escrita do código, E2 sintaxe, E3
   nomes, E4 tipos, E5 chamadas, E6 módulos e programa. Um código nunca muda de sentido nem é
   reaproveitado. A lista fica em projeto/ferramentas/CODIGOS.md, gerada por testes/paginas.py. */
int registrar_arquivo(Enlace *en, char *caminho, char *real) {   /* fica com os dois textos */
    CRESCER(en->arquivos, en->n_arquivos, en->cap_arquivos);
    en->arquivos[en->n_arquivos] = (Arquivo){ .caminho = caminho, .real = real };
    return en->n_arquivos++;
}
void diagnosticar(Enlace *en, const char *codigo, Lugar onde, const char *mensagem) {
    if (en->n_diagnosticos >= MAX_DIAGNOSTICOS) return;
    if (en->modo != EXECUTAR)   /* um módulo importado duas vezes é conferido duas vezes */
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            if (d->arquivo == en->arquivo_atual && d->onde.linha == onde.linha && strcmp(d->mensagem, mensagem) == 0) return;
        }
    en->diagnosticos[en->n_diagnosticos++] = (Diagnostico){ codigo, en->arquivo_atual, onde, xstrdup(en, mensagem) };
}

/* tamanho do caractere UTF-8 que começa em 's', ou 0 se os bytes não formam um */
int tamanho_utf8(const unsigned char *s) {
    int n = s[0] < 0x80 ? 1 : s[0] >= 0xC2 && s[0] <= 0xDF ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : s[0] >= 0xF0 && s[0] <= 0xF4 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F)) return 0;
    if ((s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)) return 0;
    return n;
}
void imprimir_json(Enlace *en, const char *texto) {
    fputc('"', en->saida);
    for (const unsigned char *s = (const unsigned char *)texto; *s; ) {
        int n = tamanho_utf8(s);
        if (n == 0) { fputs("\\ufffd", en->saida); s++; continue; }   /* JSON não aceita bytes soltos */
        if (*s == '"' || *s == '\\') { fputc('\\', en->saida); fputc(*s, en->saida); }
        else if (*s < 0x20) fprintf(en->saida, "\\u%04x", (unsigned)*s);
        else fwrite(s, 1, (size_t)n, en->saida);
        s += n;
    }
    fputc('"', en->saida);
}
/* "linha 3: mensagem", com o nome do arquivo antes se não for o principal, que é sempre o 0 */
void escrever_lugar(Enlace *en, char *buf, size_t tam, int arquivo, int linha, const char *mensagem) {
    snprintf(buf, tam, "%s%slinha %d: %s", arquivo ? en->arquivos[arquivo].caminho : "", arquivo ? ", " : "", linha, mensagem);
}
/* o programa e, depois, os módulos pelo caminho: a ordem em que foram importados não conta */
static int comparar_arquivos(Enlace *en, int a, int b) {
    if (a == b || !a || !b) return a - b;
    int r = strcmp(en->arquivos[a].relativo, en->arquivos[b].relativo);
    return r ? r : a - b;
}
static void ordenar(Enlace *en, int so_por_arquivo) {
    for (int i = 1; i < en->n_diagnosticos; i++) {   /* ordenação estável; são poucos */
        Diagnostico d = en->diagnosticos[i];
        int j = i;
        for (; j > 0; j--) {
            Diagnostico *a = &en->diagnosticos[j - 1];
            int antes = comparar_arquivos(en, a->arquivo, d.arquivo);
            if (antes < 0 || (antes == 0 && (so_por_arquivo || a->onde.linha < d.onde.linha || (a->onde.linha == d.onde.linha && a->onde.coluna <= d.onde.coluna)))) break;
            en->diagnosticos[j] = *a;
        }
        en->diagnosticos[j] = d;
    }
}
static void ordenar_diagnosticos(Enlace *en) { ordenar(en, 0); }
void ordenar_por_arquivo(Enlace *en) { ordenar(en, 1); }
/* mostra o que a conferência achou, por arquivo e linha, e encerra */
_Noreturn void terminar_verificacao(Enlace *en) {
    ordenar_diagnosticos(en);
    if (en->modo == VERIFICAR_JSON || en->modo == ANALISAR) {
        fprintf(en->saida, "{\"formato\":1,\"versao\":\"" ENLACE_VERSAO "\",\"arquivos\":[");
        for (int i = 0; i < en->n_arquivos; i++) { if (i) fputc(',', en->saida); imprimir_json(en, en->arquivos[i].caminho); }
        fprintf(en->saida, "],\"diagnosticos\":[");
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            fprintf(en->saida, "%s{\"codigo\":\"%s\",\"severidade\":\"erro\",\"arquivo\":%d,\"linha\":%d,\"inicio\":[%d,%d],\"fim\":[%d,%d],\"mensagem\":", i ? "," : "",
                    d->codigo, d->arquivo, d->onde.linha, d->onde.linha, d->onde.coluna, d->onde.linha, d->onde.fim);
            imprimir_json(en, d->mensagem);
            fputc('}', en->saida);
        }
        fputc(']', en->saida);
        if (en->modo == ANALISAR) imprimir_simbolos(en);
        fprintf(en->saida, "}\n");
    } else {
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            escrever_erros(en, "%s:%d: %s: %s\n", en->arquivos[d->arquivo].caminho, d->onde.linha, d->codigo, d->mensagem);
        }
        if (en->n_diagnosticos) escrever_erros(en, "%d erro(s) encontrado(s).\n", en->n_diagnosticos);
        else fprintf(en->saida, "Nenhum erro encontrado.\n");
    }
    encerrar(en, en->n_diagnosticos ? 1 : 0);
}
/* mostra os erros de escrita e encerra; o programa não segue para os tipos nem para a execução */
_Noreturn void terminar_leitura(Enlace *en) {
    if (en->modo != EXECUTAR) terminar_verificacao(en);
    ordenar_diagnosticos(en);
    int n = en->n_diagnosticos;
    if (n > 1) escrever_erros(en, "%d erros de escrita -- o programa não foi executado:\n", n);
    for (int i = 0; i < n; i++) {
        Diagnostico *d = &en->diagnosticos[i];
        char buf[4096];
        escrever_lugar(en, buf, sizeof buf, d->arquivo, d->onde.linha, d->mensagem);
        escrever_erros(en, "%s%s\n", n > 1 ? "  " : "erro: ", buf);
    }
    encerrar(en, 1);
}
/* Guarda um erro de escrita. Só o primeiro de cada linha: os outros costumam ser consequência dele. */
static void anotar(Enlace *en, const char *codigo, Lugar onde, const char *fmt, va_list ap) {
    char corpo[2048];
    vsnprintf(corpo, sizeof corpo, fmt, ap);
    for (int i = 0; i < en->n_diagnosticos; i++)
        if (en->diagnosticos[i].arquivo == en->arquivo_atual && en->diagnosticos[i].onde.linha == onde.linha) return;
    diagnosticar(en, codigo, onde, corpo);
}
/* erro de escrita que não atrapalha a leitura do que vem depois */
void anotar_erro(Enlace *en, const char *codigo, Lugar onde, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt); anotar(en, codigo, onde, fmt, ap); va_end(ap);
}
/* erro de escrita: a leitura continua no ponto de retomada mais próximo (ver Retomada, em parser.c) */
_Noreturn void erro_fonte(Enlace *en, const char *codigo, Lugar onde, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt); anotar(en, codigo, onde, fmt, ap); va_end(ap);
    if (en->retomada && en->n_diagnosticos < MAX_DIAGNOSTICOS) longjmp(*en->retomada, 1);
    terminar_leitura(en);
}
/* um arquivo que não dá para usar. 'onde' é o 'importar', ou linha 0 no arquivo principal */
_Noreturn void erro_arquivo(Enlace *en, const char *codigo, Lugar onde, const char *fmt, const char *caminho) {
    if (onde.linha > 0) erro_fonte(en, codigo, onde, fmt, caminho);
    escrever_erros(en, "erro: "); escrever_erros(en, fmt, caminho); escrever_erros(en, "\n");
    encerrar(en, en->modo == EXECUTAR ? 1 : 2);
}

void checar_aninhamento(Enlace *en, Lugar onde) {
    uintptr_t aqui = AQUI_NA_PILHA;
    if (aqui < en->base_pilha_analise && en->base_pilha_analise - aqui > PILHA_ANALISE) {
        en->retomada = NULL;   /* cada bloco de dentro teria o mesmo erro */
        erro_fonte(en, "E2001", onde, "código aninhado demais");
    }
}

/* ---------------- arquivos ---------------- */

int fechar_arquivo(Enlace *en) {
    FILE *f = en->arquivo_aberto;
    en->arquivo_aberto = NULL;
    return fclose(f);
}
/* Lê até o fim, sem perguntar o tamanho antes: canais e dispositivos não têm um. NULL se a
   leitura falhar (no Linux, abrir uma pasta funciona e só a leitura falha). */
char *ler_tudo(Enlace *en, FILE *f, size_t *n) {
    size_t cap = 0, len = 0, lido;
    char *buf = NULL;
    do {
        if (cap - len < 4096) { cap = cap ? cap * 2 : 8192; buf = xrealloc(en, buf, cap); }
        passo(en, NULL);
        lido = fread(buf + len, 1, cap - len - 1, f);
        len += lido;
    } while (lido > 0);
    if (ferror(f)) { xfree(en, buf); return NULL; }
    buf[len] = 0;
    *n = len;
    return buf;
}
/* fopen com caminho em UTF-8. No Windows o fopen lê o caminho na página de código do sistema:
   'relatório.txt' viraria 'relatÃ³rio.txt'. */
FILE *abrir_arquivo(Enlace *en, const char *caminho, const char *acesso) {
#ifdef _WIN32
    wchar_t wmodo[8];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, caminho, -1, NULL, 0);
    if (n <= 0 || !MultiByteToWideChar(CP_UTF8, 0, acesso, -1, wmodo, 8)) return NULL;
    wchar_t *wcaminho = xmalloc(en, (size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, caminho, -1, wcaminho, n);
    en->arquivo_aberto = _wfopen(wcaminho, wmodo);
    xfree(en, wcaminho);
#else
    en->arquivo_aberto = fopen(caminho, acesso);
#endif
    return en->arquivo_aberto;
}
/* O código de um arquivo aberto no editor, ou de 'f'. 'onde' é o 'importar' que o pediu, ou linha 0 no arquivo principal. */
char *ler_fonte(Enlace *en, const Aberto *aberto, FILE *f, const char *caminho, Lugar onde) {
    size_t n = 0;
    char *buf;
    if (aberto) { n = aberto->tam; buf = xstrndup(en, aberto->texto, n); }
    else {
        if (!f) erro_arquivo(en, "E6002", onde, "não foi possível abrir '%s'", caminho);
        buf = ler_tudo(en, f, &n);
        fechar_arquivo(en);
    }
    if (!buf) erro_arquivo(en, "E6003", onde, "falha ao ler '%s'", caminho);
    if (memchr(buf, 0, n)) erro_arquivo(en, "E6004", onde, "'%s' não é um arquivo de texto", caminho);
    /* marca invisível (BOM) que alguns editores do Windows põem no começo de arquivos UTF-8 */
    if (n >= 3 && memcmp(buf, "\xEF\xBB\xBF", 3) == 0) memmove(buf, buf + 3, n - 2);
    /* CRLF -> LF: arquivo salvo por editor do Windows vale igual. Só código-fonte passa por
       aqui — ler_arquivo_texto() devolve o conteúdo intacto. */
    char *dst = buf;
    for (const char *src = buf; *src; src++)
        if (!(src[0] == '\r' && src[1] == '\n')) *dst++ = *src;
    *dst = 0;
    return buf;
}
