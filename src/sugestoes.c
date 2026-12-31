/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* "Você quis dizer...?": o nome existente mais parecido com um que não existe (D77). Uma sugestão errada atrapalha mais que nenhuma, e por isso os
   nomes curtos só contam se a diferença for de acento ou de maiúscula. */

#include "enlace.h"

/* Próxima letra de um nome sem o acento: 'ç' vale 'c'. Cobre as letras latinas de U+00C0 a
   U+00FF e o acento escrito como caractere à parte (U+0300 a U+036F). */
static int proxima_sem_acento(const unsigned char **p) {
    static const char BASES[] = "AAAAAA?CEEEEIIII?NOOOOO??UUUUY??aaaaaa?ceeeeiiii?nooooo??uuuuy?y";
    while ((**p == 0xCC && (*p)[1]) || (**p == 0xCD && (*p)[1] && (*p)[1] <= 0xAF)) *p += 2;
    if (**p == 0xC3 && (*p)[1] >= 0x80 && (*p)[1] <= 0xBF && BASES[(*p)[1] - 0x80] != '?') {
        *p += 2;
        return BASES[(*p)[-1] - 0x80];
    }
    return **p ? *(*p)++ : 0;
}
static int minuscula(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* 0 se os nomes só diferem no acento, 1 se diferem também em maiúsculas, e -1 se são iguais ou têm letras diferentes */
static int so_muda_a_grafia(const char *a, const char *b) {
    if (strcmp(a, b) == 0) return -1;
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    int c, d, caixa = 0;
    do {
        c = proxima_sem_acento(&x);
        d = proxima_sem_acento(&y);
        if (minuscula(c) != minuscula(d)) return -1;
        caixa |= c != d;
    } while (c);
    return caixa;
}
/* 1 se os nomes são diferentes, mas só no acento ('preço' e 'preco') */
int so_muda_acento(const char *a, const char *b) { return so_muda_a_grafia(a, b) == 0; }

static int letras(const char *s, int *para) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; ; n++) {
        int c = proxima_sem_acento(&p);
        if (!c || n == MAX_LETRAS) return c ? -1 : n;
        para[n] = minuscula(c);
    }
}
static int digito(int c) { return c >= '0' && c <= '9'; }
/* Quantas letras trocar, pôr, tirar ou inverter com a vizinha para ir de 'a' a 'b'. 'valor1' e 'valor2' são nomes diferentes de propósito, e não um
   engano: mexer em um número conta como mais que o máximo. */
static int distancia(const int *a, int n, const int *b, int m, int maximo) {
    int linhas[3][MAX_LETRAS + 1], *antes = linhas[0], *ant = linhas[1], *atual = linhas[2];
#define PESO(c) (digito(c) ? maximo + 1 : 1)
    ant[0] = 0;
    for (int j = 1; j <= m; j++) ant[j] = ant[j - 1] + PESO(b[j - 1]);
    for (int i = 1; i <= n; i++) {
        int menor = atual[0] = ant[0] + PESO(a[i - 1]);
        for (int j = 1; j <= m; j++) {
            int c = a[i - 1], d = b[j - 1];
            int v = ant[j - 1] + (c == d ? 0 : digito(c) || digito(d) ? maximo + 1 : 1);
            if (ant[j] + PESO(c) < v) v = ant[j] + PESO(c);
            if (atual[j - 1] + PESO(d) < v) v = atual[j - 1] + PESO(d);
            if (i > 1 && j > 1 && c == b[j - 2] && d == a[i - 2] && c != d && !digito(c) && !digito(d) && antes[j - 2] + 1 < v) v = antes[j - 2] + 1;
            atual[j] = v;
            if (v < menor) menor = v;
        }
        if (menor > maximo) return menor;
        int *sobra = antes; antes = ant; ant = atual; atual = sobra;
    }
#undef PESO
    return ant[m];
}

Sugestao procurar_parecido(const char *nome) {
    Sugestao s = { .nome = nome, .diferenca = INT_MAX };
    s.n = letras(nome, s.letras);
    return s;
}
/* guarda 'candidato' se ele for mais parecido que o melhor até aqui: entre iguais, vale o primeiro */
void considerar(Enlace *en, Sugestao *s, const char *candidato) {
    passo(en, NULL);
    if (s->diferenca == 0 || en->n_diagnosticos >= MAX_DIAGNOSTICOS) return;   /* a mensagem não seria mostrada */
    int grafia = so_muda_a_grafia(s->nome, candidato), b[MAX_LETRAS];
    if (grafia < 0) {
        if (s->n < 0 || strcmp(s->nome, candidato) == 0) return;
        int m = letras(candidato, b), maior = m > s->n ? m : s->n, maximo = maior < 4 ? 0 : maior < 8 ? 1 : 2;
        if (m < 0 || maior - (m < s->n ? m : s->n) > maximo) return;
        int d = distancia(s->letras, s->n, b, m, maximo);
        if (d > maximo) return;
        int maiuscula = isupper((unsigned char)*s->nome) != 0;   /* entre dois à mesma distância, o tipo é de quem escreveu como tipo */
        grafia = 2 * d + (maiuscula != (isupper((unsigned char)*candidato) != 0));
    }
    if (grafia < s->diferenca) { s->diferenca = grafia; s->achado = candidato; }
}

/* final da mensagem de nome não encontrado; vale até a próxima chamada */
const char *voce_quis_dizer(Enlace *en, const char *certo) {
    if (!certo) return "";
    snprintf(en->texto_sugestao, sizeof en->texto_sugestao, ". Você quis dizer '%s'?", certo);
    return en->texto_sugestao;
}
