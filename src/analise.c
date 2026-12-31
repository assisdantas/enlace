/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* O que um editor precisa saber do programa (--analisar) e da linguagem (--descrever-linguagem).

   O parser guarda onde está cada nome; o checador, ao resolver um nome, chama usar_simbolo(). Fora de
   --analisar, nada disto guarda coisa alguma. O contrato está em projeto/ferramentas/ARCHITECTURE.md. */

#include "enlace.h"

/* Número do símbolo, a partir de 1; 0 fora de --analisar. Um arquivo importado duas vezes passa duas vezes
   por aqui: o mesmo lugar é o mesmo símbolo. */
int criar_simbolo(Enlace *en, const char *classe, const char *nome, Lugar onde, int dono) {
    if (en->modo != ANALISAR || onde.linha == 0) return 0;
    for (int i = en->n_simbolos - 1; i >= 0; i--) {
        Simbolo *s = &en->simbolos[i];
        if (s->onde.linha == onde.linha && s->onde.coluna == onde.coluna && s->arquivo == en->arquivo_atual) return i + 1;
    }
    for (const char *p = nome; *p; p++) if (*p == '.' || *p == ':') nome = p + 1;   /* sem o apelido */
    CRESCER(en->simbolos, en->n_simbolos, en->cap_simbolos);
    en->simbolos[en->n_simbolos++] = (Simbolo){ .classe = classe, .nome = xstrdup(en, nome), .arquivo = en->arquivo_atual,
                                                .onde = onde, .dono = dono, .modulo = -1 };
    return en->n_simbolos;
}
void usar_simbolo(Enlace *en, int simbolo, Lugar onde) {
    if (simbolo == 0 || onde.linha == 0) return;
    CRESCER(en->ocorrencias, en->n_ocorrencias, en->cap_ocorrencias);
    en->ocorrencias[en->n_ocorrencias++] = (Ocorrencia){ simbolo, en->arquivo_atual, onde };
}

static int comparar_ocorrencias(const void *a, const void *b) {
    const Ocorrencia *x = a, *y = b;
    int d = x->arquivo - y->arquivo;
    if (!d) d = x->onde.linha - y->onde.linha;
    if (!d) d = x->onde.coluna - y->onde.coluna;
    return d ? d : x->simbolo - y->simbolo;
}
static void imprimir_lugar(Enlace *en, int arquivo, Lugar onde) {
    fprintf(en->saida, "\"arquivo\":%d,\"inicio\":[%d,%d],\"fim\":[%d,%d]", arquivo, onde.linha, onde.coluna, onde.linha, onde.fim);
}
/* continuação do documento de terminar_verificacao() */
void imprimir_simbolos(Enlace *en) {
    fprintf(en->saida, ",\"simbolos\":[");
    for (int i = 0; i < en->n_simbolos; i++) {
        Simbolo *s = &en->simbolos[i];
        fprintf(en->saida, "%s{\"id\":%d,\"classe\":\"%s\",\"nome\":", i ? "," : "", i + 1, s->classe);
        imprimir_json(en, s->nome);
        fputc(',', en->saida);
        imprimir_lugar(en, s->arquivo, s->onde);
        if (s->tipo) { fprintf(en->saida, ",\"tipo\":"); imprimir_json(en, s->tipo); }
        if (s->simbolo_do_tipo) fprintf(en->saida, ",\"simboloDoTipo\":%d", s->simbolo_do_tipo);
        if (s->dono) fprintf(en->saida, ",\"dono\":%d", s->dono);
        if (s->ate) fprintf(en->saida, ",\"ate\":%d", s->ate);
        if (s->modulo >= 0) fprintf(en->saida, ",\"modulo\":%d", s->modulo);
        if (s->privado) fprintf(en->saida, ",\"privado\":true");
        if (s->opcional) fprintf(en->saida, ",\"opcional\":true");
        if (s->variadico) fprintf(en->saida, ",\"variadico\":true");
        if (s->fixo) fprintf(en->saida, ",\"fixo\":true");
        fputc('}', en->saida);
    }
    fprintf(en->saida, "],\"ocorrencias\":[");
    if (en->n_ocorrencias) qsort(en->ocorrencias, (size_t)en->n_ocorrencias, sizeof *en->ocorrencias, comparar_ocorrencias);
    for (int i = 0; i < en->n_ocorrencias; i++) {
        Ocorrencia *o = &en->ocorrencias[i];
        if (i && comparar_ocorrencias(o - 1, o) == 0) continue;
        fprintf(en->saida, "%s{\"simbolo\":%d,", i ? "," : "", o->simbolo);
        imprimir_lugar(en, o->arquivo, o->onde);
        fputc('}', en->saida);
    }
    fputc(']', en->saida);
}

/* ---------------- arquivos abertos no editor ----------------
   Texto que ainda não foi salvo, no lugar do que está no disco. Para cada arquivo: o tamanho em bytes, um
   espaço, o caminho e uma quebra de linha; depois o conteúdo e outra quebra de linha. */
static _Noreturn void entrada_invalida(Enlace *en) {
    fprintf(en->erros, "erro: a lista de arquivos abertos está fora do formato\n");
    encerrar(en, 2);
}
void ler_abertos(Enlace *en, FILE *f) {
    size_t n = 0;
    char *p = ler_tudo(en, f, &n), *fim = p ? p + n : NULL;
    if (!p) entrada_invalida(en);
    while (p < fim) {
        size_t tam = 0;
        char *ini = p;
        for (; p < fim && isdigit((unsigned char)*p) && tam <= n; p++) tam = tam * 10 + (size_t)(*p - '0');
        char *quebra = p < fim ? memchr(p, '\n', (size_t)(fim - p)) : NULL;
        if (p == ini || *p != ' ' || !quebra || tam >= (size_t)(fim - quebra - 1) || quebra[1 + tam] != '\n') entrada_invalida(en);
        *quebra = 0;
        CRESCER(en->abertos, en->n_abertos, en->cap_abertos);
        en->abertos[en->n_abertos++] = (Aberto){ .caminho = p + 1, .texto = quebra + 1, .tam = tam };
        normalizar_caminho(p + 1);
        int negado;
        char *real = identificar_arquivo(en, p + 1, 0, &negado);
        en->abertos[en->n_abertos - 1].real = real;
        p = quebra + 1 + tam + 1;
    }
}
/* o programa, pelo nome dado a ele; um módulo, só pelo caminho real */
const Aberto *achar_aberto(Enlace *en, const char *caminho, const char *real) {
    for (int i = 0; i < en->n_abertos; i++) {
        const Aberto *a = &en->abertos[i];
        if ((caminho && strcmp(a->caminho, caminho) == 0) || (real && a->real && strcmp(a->real, real) == 0)) return a;
    }
    return NULL;
}

/* ---------------- a linguagem ---------------- */

static const char *nome_do_parametro(char letra) {
    switch (letra) {
        case 'i': return "inteiro";
        case 'n': return "número";
        case 't': return "texto";
        case 'd': return "data";
        case 'l': return "Lista";
        case 'm': return "Lista ou texto";
        case 'T': return "Tarefa";
        default: return "qualquer";
    }
}
void descrever_linguagem(Enlace *en) {
    FILE *f = en->saida;
    fprintf(f, "{\"formato\":1,\"versao\":\"" ENLACE_VERSAO "\",\"palavras\":[");
    for (int i = 0; palavra_chave(i); i++) fprintf(f, "%s\"%s\"", i ? "," : "", palavra_chave(i));
    fprintf(f, "],\"tipos\":[\"inteiro\",\"inteiro32\",\"inteiro64\",\"decimal\",\"texto\",\"booleano\",\"data\",\"Lista\",\"Opcional\",\"Resultado\",\"Tarefa\",\"Funcao\"],"
               "\"construtores\":[\"Algo\",\"Nada\",\"Ok\",\"Erro\"],\"funcoes\":[");
    for (const BuiltinDef *b = BUILTINS; b->nome; b++) {
        fprintf(f, "%s{\"nome\":\"%s\"", b == BUILTINS ? "" : ",", b->nome);
        if (b->params[0] == '*') fprintf(f, ",\"livre\":true");   /* qualquer quantidade, de qualquer tipo */
        else {
            fprintf(f, ",\"parametros\":[");
            for (const char *p = b->params; *p; p++) if (*p != '|') fprintf(f, "%s\"%s\"", p == b->params ? "" : ",", nome_do_parametro(*p));
            fputc(']', f);
            if (strchr(b->params, '|')) fprintf(f, ",\"opcionais\":%d", (int)strlen(strchr(b->params, '|') + 1));
        }
        Tipo *args[8] = {0};
        Tipo *r = b->checar(en, args, b->params[0] == '*' ? 0 : (int)strcspn(b->params, "|"));
        if (r && r->base != TB_DESCONHECIDO) { fprintf(f, ",\"tipo\":"); imprimir_json(en, tipo_nome_legivel(en, r)); }
        fputc('}', f);
    }
    fprintf(f, "]}\n");
}
