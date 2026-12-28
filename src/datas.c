/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Datas do calendário gregoriano, de 0001-01-01 a 9999-12-31, guardadas como o número do dia:
   o dia 1 é 0001-01-01, uma segunda-feira. Sem hora nem fuso. */

#include "enlace.h"

static int bissexto(int ano) { return ano % 4 == 0 && (ano % 100 != 0 || ano % 400 == 0); }
static int dias_do_mes(int ano, int mes) {
    static const char dias[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return mes == 2 && bissexto(ano) ? 29 : dias[mes - 1];
}
static long long dias_antes_do_ano(long long ano) {
    ano--;
    return ano * 365 + ano / 4 - ano / 100 + ano / 400;
}
/* 0 se a data não existe */
long long data_montar(long long ano, long long mes, long long dia) {
    if (ano < 1 || ano > 9999 || mes < 1 || mes > 12 || dia < 1 || dia > dias_do_mes((int)ano, (int)mes)) return 0;
    long long n = dias_antes_do_ano(ano) + dia;
    for (int m = 1; m < mes; m++) n += dias_do_mes((int)ano, m);
    return n;
}
void data_partes(long long n, int *ano, int *mes, int *dia) {
    int a = (int)(n * 400 / 146097) + 1;   /* 146097 dias em 400 anos; erra por no máximo 1 */
    while (dias_antes_do_ano(a) >= n) a--;
    while (dias_antes_do_ano(a + 1) < n) a++;
    int resto = (int)(n - dias_antes_do_ano(a)), m = 1;
    while (resto > dias_do_mes(a, m)) resto -= dias_do_mes(a, m++);
    *ano = a; *mes = m; *dia = resto;
}
int data_dia_semana(long long n) { return (int)((n - 1) % 7) + 1; }
int data_valida(long long n) { return n >= 1 && n <= DATA_MAX; }

/* o mesmo dia, 'meses' depois; se ele não existe naquele mês, o último dia do mês. 0 se passa do limite */
long long data_somar_meses(long long n, long long meses) {
    int ano, mes, dia;
    if (meses < -120000 || meses > 120000) return 0;
    data_partes(n, &ano, &mes, &dia);
    long long total = ano * 12LL + mes - 1 + meses;
    if (total < 12 || total >= 120000) return 0;
    ano = (int)(total / 12); mes = (int)(total % 12) + 1;
    int ultimo = dias_do_mes(ano, mes);
    return data_montar(ano, mes, dia < ultimo ? dia : ultimo);
}
/* só 'aaaa-mm-dd'; 0 se não é uma data */
long long data_ler(const char *s) {
    if (strlen(s) != 10) return 0;
    for (int i = 0; i < 10; i++) if (i == 4 || i == 7 ? s[i] != '-' : !isdigit((unsigned char)s[i])) return 0;
    return data_montar(atoi(s), atoi(s + 5), atoi(s + 8));
}
void data_texto(long long n, char *out) {
    int ano, mes, dia;
    data_partes(n, &ano, &mes, &dia);
    snprintf(out, DATA_TEXTO, "%04d-%02d-%02d", ano, mes, dia);
}
/* a data de hoje no fuso do computador */
long long data_hoje(void) {
#ifdef _WIN32
    SYSTEMTIME t;
    GetLocalTime(&t);
    return data_montar(t.wYear, t.wMonth, t.wDay);
#else
    time_t agora = time(NULL);
    struct tm t;
    localtime_r(&agora, &t);
    return data_montar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
#endif
}
