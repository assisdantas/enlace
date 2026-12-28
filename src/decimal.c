/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Decimal exato: um inteiro de até 38 dígitos e a quantidade de casas depois do ponto (0 a 38).

   O valor fica sempre sem zeros à direita, então cada número tem uma forma só. Conta cujo resultado
   exato não cabe em 38 dígitos perde casas, com arredondamento; se é a parte inteira que não cabe, a
   função devolve 0 e quem chamou dá o erro. Nada aqui usa ponto flutuante, menos dec_de_double e
   dec_para_double, para as funções que só existem aproximadas (seno, log...).

   Os resultados intermediários têm até 77 dígitos e cabem nos 256 bits de 'Grande'. Não se usa
   __int128, que não existe nos processadores de 32 bits. */

#include "enlace.h"

#define PARTES 8
typedef struct { uint32_t p[PARTES]; } Grande;   /* a parte menos significativa vem primeiro */

static const uint32_t POT10[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};

static Grande de_decimal(Decimal d) {
    return (Grande){{ (uint32_t)d.baixo, (uint32_t)(d.baixo >> 32), (uint32_t)d.alto, (uint32_t)(d.alto >> 32) }};
}
static int partes_usadas(const Grande *g) {
    int n = PARTES;
    while (n && !g->p[n - 1]) n--;
    return n;
}
static int comparar(const Grande *a, const Grande *b) {
    for (int i = PARTES - 1; i >= 0; i--) if (a->p[i] != b->p[i]) return a->p[i] > b->p[i] ? 1 : -1;
    return 0;
}
static void somar(Grande *a, const Grande *b) {
    uint64_t vai = 0;
    for (int i = 0; i < PARTES; i++) { vai += (uint64_t)a->p[i] + b->p[i]; a->p[i] = (uint32_t)vai; vai >>= 32; }
}
/* a >= b */
static void subtrair(Grande *a, const Grande *b) {
    uint64_t falta = 0;
    for (int i = 0; i < PARTES; i++) {
        uint64_t x = (uint64_t)a->p[i] - b->p[i] - falta;
        a->p[i] = (uint32_t)x; falta = x >> 63;
    }
}
static void vezes_pequeno(Grande *g, uint32_t m) {
    uint64_t vai = 0;
    for (int i = 0; i < PARTES; i++) { vai += (uint64_t)g->p[i] * m; g->p[i] = (uint32_t)vai; vai >>= 32; }
}
static uint32_t dividir_pequeno(Grande *g, uint32_t d) {
    uint64_t resto = 0;
    for (int i = partes_usadas(g) - 1; i >= 0; i--) {
        resto = resto << 32 | g->p[i];
        g->p[i] = (uint32_t)(resto / d); resto %= d;
    }
    return (uint32_t)resto;
}
static void vezes_pot10(Grande *g, int n) {
    for (; n > 9; n -= 9) vezes_pequeno(g, POT10[9]);
    vezes_pequeno(g, POT10[n]);
}
/* só para a e b de até 128 bits */
static Grande multiplicar(const Grande *a, const Grande *b) {
    Grande r = {{0}};
    for (int i = 0; i < PARTES / 2; i++) {
        uint64_t vai = 0;
        for (int j = 0; j < PARTES / 2; j++) {
            vai += (uint64_t)a->p[i] * b->p[j] + r.p[i + j];
            r.p[i + j] = (uint32_t)vai; vai >>= 32;
        }
        r.p[i + PARTES / 2] = (uint32_t)vai;
    }
    return r;
}
/* 'a' vira o resto, e o quociente é devolvido. Divisão longa em base 2^32: cada parte do quociente é
   estimada pelas duas mais altas do divisor, e a estimativa erra por no máximo 2. */
static Grande dividir(Grande *a, const Grande *b) {
    Grande q = {{0}};
    int nb = partes_usadas(b), na = partes_usadas(a);
    if (nb == 1) {
        q = *a;
        uint32_t resto = dividir_pequeno(&q, b->p[0]);
        *a = (Grande){{resto}};
        return q;
    }
    if (comparar(a, b) < 0) return q;
    int s = 0;   /* desloca os dois até o divisor começar por um bit 1 */
    while (!((b->p[nb - 1] << s) & 0x80000000u)) s++;
    uint32_t u[PARTES + 1] = {0}, v[PARTES] = {0};
    for (int i = nb - 1; i >= 0; i--) v[i] = b->p[i] << s | (s && i ? b->p[i - 1] >> (32 - s) : 0);
    u[na] = s ? a->p[na - 1] >> (32 - s) : 0;
    for (int i = na - 1; i >= 0; i--) u[i] = a->p[i] << s | (s && i ? a->p[i - 1] >> (32 - s) : 0);
    for (int j = na - nb; j >= 0; j--) {
        uint64_t alto = (uint64_t)u[j + nb] << 32 | u[j + nb - 1];
        uint64_t qe = alto / v[nb - 1], re = alto % v[nb - 1];
        while (qe >> 32 || qe * v[nb - 2] > (re << 32 | u[j + nb - 2])) {
            qe--; re += v[nb - 1];
            if (re >> 32) break;
        }
        uint64_t vai = 0, falta = 0;
        for (int i = 0; i < nb; i++) {
            vai += qe * v[i];
            uint64_t x = (uint64_t)u[i + j] - (uint32_t)vai - falta;
            u[i + j] = (uint32_t)x; falta = x >> 63; vai >>= 32;
        }
        uint64_t x = (uint64_t)u[j + nb] - vai - falta;
        u[j + nb] = (uint32_t)x;
        if (x >> 63) {   /* passou por 1: devolve um divisor */
            qe--;
            vai = 0;
            for (int i = 0; i < nb; i++) { vai += (uint64_t)u[i + j] + v[i]; u[i + j] = (uint32_t)vai; vai >>= 32; }
            u[j + nb] += (uint32_t)vai;
        }
        q.p[j] = (uint32_t)qe;
    }
    *a = (Grande){{0}};
    for (int i = 0; i < nb; i++) a->p[i] = u[i] >> s | (s ? (uint32_t)((uint64_t)u[i + 1] << (32 - s)) : 0);
    return q;
}
static int contar_digitos(Grande g) {
    int n = 0;
    while (partes_usadas(&g) > 1) { dividir_pequeno(&g, POT10[9]); n += 9; }
    for (uint32_t x = g.p[0]; x; x /= 10) n++;
    return n;
}

/* tira n dígitos do fim. Diz como o que saiu se compara com a metade: 0 nada, 1 menos, 2 igual, 3 mais. */
static int tirar_digitos(Grande *g, int n) {
    int sobra = 0;
    for (; n > 1; ) { int k = n - 1 > 9 ? 9 : n - 1; sobra |= dividir_pequeno(g, POT10[k]) != 0; n -= k; }
    uint32_t dig = n ? dividir_pequeno(g, 10) : 0;
    return dig > 5 || (dig == 5 && sobra) ? 3 : dig == 5 ? 2 : dig || sobra ? 1 : 0;
}
static int sobe(int saiu, Arredondamento modo, int neg, int impar) {
    switch (modo) {
        case ARR_METADE: return saiu >= 2;
        case ARR_PAR: return saiu == 3 || (saiu == 2 && impar);
        case ARR_PISO: return saiu && neg;
        case ARR_TETO: return saiu && !neg;
        default: return 0;
    }
}
static const Grande UM = {{1}};

/* g / 10^escala na forma do Decimal; 0 se a parte inteira não cabe */
static int montar(Grande g, int escala, int neg, Decimal *out) {
    if (escala < 0) { vezes_pot10(&g, -escala); escala = 0; }
    int n = contar_digitos(g), corta = n - DEC_DIGITOS;
    if (corta > escala) return 0;
    if (corta < escala - DEC_DIGITOS) corta = escala - DEC_DIGITOS;
    if (corta > 0) {
        if (corta > n) g = (Grande){{0}};
        else if (sobe(tirar_digitos(&g, corta), ARR_METADE, neg, 0)) somar(&g, &UM);
        escala -= corta;
        if (contar_digitos(g) > DEC_DIGITOS) {   /* 99...9 virou 100...0 */
            if (!escala) return 0;
            dividir_pequeno(&g, 10); escala--;
        }
    }
    if (!partes_usadas(&g)) { *out = (Decimal){0}; return 1; }
    for (int k = 9; k; k = k == 9 ? 1 : 0)
        while (escala >= k) {
            Grande menor = g;
            if (dividir_pequeno(&menor, POT10[k])) break;
            g = menor; escala -= k;
        }
    out->baixo = g.p[0] | (uint64_t)g.p[1] << 32;
    out->alto = g.p[2] | (uint64_t)g.p[3] << 32;
    out->escala = escala; out->neg = neg;
    return 1;
}
static Decimal montar64(uint64_t c, int escala, int neg) {
    while (escala && c % 10 == 0) { c /= 10; escala--; if (!c) escala = 0; }
    return (Decimal){ .baixo = c, .escala = escala, .neg = c && neg };
}

Decimal dec_de_int(long long i) {
    return (Decimal){ .baixo = i < 0 ? 0 - (uint64_t)i : (uint64_t)i, .neg = i < 0 };
}
int dec_para_int(Decimal d, long long *out) {
    if (d.escala || d.alto || d.baixo > (uint64_t)LLONG_MAX + d.neg) return 0;
    *out = d.neg ? -(long long)(d.baixo - 1) - 1 : (long long)d.baixo;
    return 1;
}
int dec_zero(Decimal d) { return !d.alto && !d.baixo; }

/* deixa os dois com a mesma escala, a maior */
static void alinhar(Decimal a, Decimal b, Grande *ga, Grande *gb) {
    *ga = de_decimal(a); *gb = de_decimal(b);
    if (a.escala < b.escala) vezes_pot10(ga, b.escala - a.escala);
    if (b.escala < a.escala) vezes_pot10(gb, a.escala - b.escala);
}
int dec_comparar(Decimal a, Decimal b) {
    if (a.neg != b.neg) return a.neg ? -1 : 1;
    int c;
    if (a.escala == b.escala) c = a.alto != b.alto ? (a.alto > b.alto ? 1 : -1) : (a.baixo > b.baixo) - (a.baixo < b.baixo);
    else { Grande ga, gb; alinhar(a, b, &ga, &gb); c = comparar(&ga, &gb); }
    return a.neg ? -c : c;
}
/* a + b, ou a - b se 'menos' */
int dec_somar(Decimal a, Decimal b, int menos, Decimal *out) {
    if (menos && !dec_zero(b)) b.neg = !b.neg;
    int escala = a.escala > b.escala ? a.escala : b.escala;
    if (!a.alto && !b.alto) {
        uint64_t x = a.baixo, y = b.baixo, r;
        int cabe = 1;
        for (int k = a.escala; cabe && k < escala; k++) cabe = !__builtin_mul_overflow(x, 10, &x);
        for (int k = b.escala; cabe && k < escala; k++) cabe = !__builtin_mul_overflow(y, 10, &y);
        if (cabe && a.neg != b.neg) { *out = x >= y ? montar64(x - y, escala, a.neg) : montar64(y - x, escala, b.neg); return 1; }
        if (cabe && !__builtin_add_overflow(x, y, &r)) { *out = montar64(r, escala, a.neg); return 1; }
    }
    Grande ga, gb;
    alinhar(a, b, &ga, &gb);
    if (a.neg == b.neg) { somar(&ga, &gb); return montar(ga, escala, a.neg, out); }
    if (comparar(&ga, &gb) >= 0) { subtrair(&ga, &gb); return montar(ga, escala, a.neg, out); }
    subtrair(&gb, &ga);
    return montar(gb, escala, b.neg, out);
}
int dec_multiplicar(Decimal a, Decimal b, Decimal *out) {
    int escala = a.escala + b.escala, neg = a.neg != b.neg;
    uint64_t r;
    if (!a.alto && !b.alto && escala <= DEC_DIGITOS && !__builtin_mul_overflow(a.baixo, b.baixo, &r)) {
        *out = montar64(r, escala, neg);
        return 1;
    }
    Grande ga = de_decimal(a), gb = de_decimal(b);
    return montar(multiplicar(&ga, &gb), escala, neg, out);
}
/* b != 0 */
int dec_dividir(Decimal a, Decimal b, Decimal *out) {
    int neg = a.neg != b.neg;
    if (dec_zero(a)) { *out = a; return 1; }
    Grande ga = de_decimal(a), gb = de_decimal(b);
    /* um dígito a mais que o necessário: ele decide o arredondamento, e o que vier depois dele não o muda */
    int k = DEC_DIGITOS + 1 - a.escala + b.escala, k2 = DEC_DIGITOS + 1 + contar_digitos(gb) - contar_digitos(ga);
    if (k2 < k) k = k2;
    vezes_pot10(&ga, k);
    return montar(dividir(&ga, &gb), a.escala - b.escala + k, neg, out);
}
/* b != 0; o resto tem o sinal de a, e é sempre exato */
Decimal dec_resto(Decimal a, Decimal b) {
    Grande ga, gb;
    Decimal r = {0};
    alinhar(a, b, &ga, &gb);
    dividir(&ga, &gb);
    montar(ga, a.escala > b.escala ? a.escala : b.escala, a.neg, &r);
    return r;
}
Decimal dec_arredondar(Decimal d, int casas, Arredondamento modo) {
    if (casas >= d.escala) return d;
    Grande g = de_decimal(d);
    int saiu = tirar_digitos(&g, d.escala - casas);
    if (sobe(saiu, modo, d.neg, g.p[0] & 1)) somar(&g, &UM);
    montar(g, casas, d.neg, &d);
    return d;
}
/* arredonda para 'escala' casas; 0 se depois disso a parte inteira tem mais de precisao - escala dígitos */
int dec_ajustar(Decimal *d, int precisao, int escala) {
    *d = dec_arredondar(*d, escala, ARR_METADE);
    Grande g = de_decimal(*d);
    return contar_digitos(g) - d->escala <= precisao - escala;
}
/* d >= 0. Maior inteiro cujo quadrado cabe em d * 10^(2 * casas), e o arredondamento pelo que sobrou. */
Decimal dec_raiz(Decimal d) {
    if (dec_zero(d)) return d;
    Grande n = de_decimal(d);
    int casas = (2 * DEC_DIGITOS - contar_digitos(n) + d.escala) / 2;
    if (casas > DEC_DIGITOS) casas = DEC_DIGITOS;
    vezes_pot10(&n, 2 * casas - d.escala);
    int bits = partes_usadas(&n) * 32;
    Grande x = {{0}};
    x.p[bits / 64] = bits % 64 ? 0x10000u : 1u;   /* 2^(bits / 2), que não é menor que a raiz */
    for (;;) {   /* Newton, descendo até parar */
        Grande resto = n, y = dividir(&resto, &x);
        somar(&y, &x);
        dividir_pequeno(&y, 2);
        if (comparar(&y, &x) >= 0) break;
        x = y;
    }
    Grande quadrado = multiplicar(&x, &x);
    subtrair(&n, &quadrado);
    if (comparar(&n, &x) > 0) somar(&x, &UM);
    montar(x, casas, 0, &d);
    return d;
}

static int maior_que_um(Decimal d) { d.neg = 0; return dec_comparar(d, dec_de_int(1)) > 0; }
static int potencia_natural(Decimal base, uint64_t n, Decimal *out) {
    *out = dec_de_int(1);
    for (;;) {
        if (n & 1 && !dec_multiplicar(*out, base, out)) return 0;
        if (!(n >>= 1)) return 1;
        if (!dec_multiplicar(base, base, &base)) return 0;
    }
}
/* expoente inteiro; base e expoente não podem ser 0 e negativo ao mesmo tempo */
int dec_potencia(Decimal base, Decimal expoente, Decimal *out) {
    long long e;
    Decimal um = dec_de_int(1), inversa, r;
    int grande = maior_que_um(base);
    if (!dec_para_int(expoente, &e)) {   /* só 0, 1 e -1 não estouram nem somem */
        if (grande != expoente.neg && (grande || base.escala)) return 0;
        *out = grande || base.escala || dec_zero(base) ? (Decimal){0} : um;
        out->neg = base.neg && !dec_zero(*out) && expoente.baixo & 1;
        return 1;
    }
    if (e >= 0) return potencia_natural(base, (uint64_t)e, out);
    uint64_t n = 0 - (uint64_t)e;
    if (grande && potencia_natural(base, n, &r)) return dec_dividir(um, r, out);
    return dec_dividir(um, base, &inversa) && potencia_natural(inversa, n, out);
}

/* '-'? dígitos ('.' dígitos)? e mais nada. 1 leu, 0 não é um número, -1 não cabe em 38 dígitos */
int dec_ler(const char *s, Decimal *out) {
    Grande g = {{0}};
    int neg = *s == '-', digitos = 0, zeros = 0, casas = -1;
    if (neg) s++;
    if (!isdigit((unsigned char)*s)) return 0;
    for (; *s; s++) {
        if (*s == '.' && casas < 0 && isdigit((unsigned char)s[1])) { casas = 0; continue; }
        if (!isdigit((unsigned char)*s)) return 0;
        if (casas >= 0) casas++;
        if (*s == '0') { zeros++; continue; }   /* só contam se vier outro dígito depois */
        if (digitos >= 0) {
            digitos += digitos ? zeros + 1 : 1;
            if (digitos > DEC_DIGITOS) digitos = -1;
            else { vezes_pot10(&g, digitos > 1 ? zeros : 0); vezes_pequeno(&g, 10); somar(&g, &(Grande){{(uint32_t)(*s - '0')}}); }
        }
        zeros = 0;
    }
    if (digitos < 0) return -1;
    if (!digitos) { *out = (Decimal){0}; return 1; }
    int escala = (casas > 0 ? casas : 0) - zeros;   /* negativa: faltam zeros no fim da parte inteira */
    if (escala > DEC_DIGITOS || digitos - escala > DEC_DIGITOS) return -1;
    return montar(g, escala, neg, out);
}
/* como no código, com ponto e sem zeros à direita; devolve o tamanho */
int dec_texto(Decimal d, char *out) {
    char dig[DEC_TEXTO];
    int n = 0;
    Grande g = de_decimal(d);
    while (partes_usadas(&g)) {
        uint32_t x = dividir_pequeno(&g, POT10[9]);
        for (int i = 0; i < 9 && (x || partes_usadas(&g)); i++, x /= 10) dig[n++] = (char)('0' + x % 10);
    }
    while (n <= d.escala) dig[n++] = '0';
    char *p = out;
    if (d.neg) *p++ = '-';
    while (n) { if (n == d.escala) *p++ = '.'; *p++ = dig[--n]; }
    *p = 0;
    return (int)(p - out);
}

double dec_para_double(Decimal d) {
    char buf[DEC_TEXTO + 8];
    int escala = d.escala;
    d.escala = 0;   /* sem ponto, que muda com o idioma do sistema */
    snprintf(buf + dec_texto(d, buf), 8, "e-%d", escala);
    return strtod(buf, NULL);
}
/* com 15 dígitos significativos, que é o que um double garante; 0 se não é número ou não cabe */
int dec_de_double(double x, Decimal *out) {
    char buf[40];
    Grande g = {{0}};
    if (!isfinite(x)) return 0;
    snprintf(buf, sizeof buf, "%.14e", fabs(x));
    char *p = buf;
    for (; *p != 'e'; p++) if (isdigit((unsigned char)*p)) { vezes_pequeno(&g, 10); somar(&g, &(Grande){{(uint32_t)(*p - '0')}}); }
    int expoente = atoi(p + 1);
    return expoente < DEC_DIGITOS && montar(g, 14 - expoente, x < 0, out);
}
