/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Que arquivos o programa pode abrir (D65). */

#include "enlace.h"
#ifndef _WIN32
#include <sys/stat.h>
#endif

/* A comparação é entre caminhos reais, dados pelo sistema: sem "..", sem atalhos e sem nomes curtos do Windows. O arquivo aberto é o do
   caminho já conferido, e não o que o programa escreveu. Isso vale contra o próprio programa, que não cria atalhos; outro processo que
   troque uma pasta por um atalho entre a conferência e a abertura está fora do que dá para garantir aqui. */

#ifdef _WIN32
#define SEPARADOR '\\'
#define MENOR_RAIZ 3   /* "C:\" */
static wchar_t *para_utf16(Enlace *en, const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = xmalloc(en, (size_t)n * sizeof *w);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
/* NULL se o nome não puder ser escrito em UTF-8 */
static char *para_utf8(Enlace *en, const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = xmalloc(en, (size_t)n);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
static char *caminho_completo(Enlace *en, const char *caminho) {
    wchar_t *w = para_utf16(en, caminho);
    if (!w) return NULL;
    char *r = NULL;
    DWORD n = GetFullPathNameW(w, 0, NULL, NULL);
    if (n) {
        wchar_t *inteiro = xmalloc(en, n * sizeof *inteiro);
        DWORD m = GetFullPathNameW(w, n, inteiro, NULL);
        if (m && m < n) r = para_utf8(en, inteiro);
        xfree(en, inteiro);
    }
    xfree(en, w);
    return r;
}
/* Com "\\?\", o Windows usa o nome como está. Sem isso, ele tira espaços e pontos só do fim: a pasta "livre " não existiria no meio de um
   caminho, e seria "livre" ao perguntar só por ela. */
static wchar_t *nome_exato(Enlace *en, const char *completo) {
    if (strncmp(completo, "\\\\?\\", 4) == 0) return para_utf16(en, completo);   /* um caminho real já vem assim */
    int rede = completo[0] == '\\';
    size_t n = strlen(completo) + 9;
    char *s = xmalloc(en, n);
    snprintf(s, n, "%s%s", rede ? "\\\\?\\UNC" : "\\\\?\\", completo + rede);
    wchar_t *w = para_utf16(en, s);
    xfree(en, s);
    return w;
}
static char *caminho_real(Enlace *en, const char *completo) {
    wchar_t *w = nome_exato(en, completo);
    if (!w) return NULL;
    HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    xfree(en, w);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    wchar_t real[4096];   /* sem pedir memória aqui: o limite dela abandonaria 'h' aberto */
    DWORD n = GetFinalPathNameByHandleW(h, real, 4096, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    return n && n < 4096 ? para_utf8(en, real) : NULL;
}
static int existe(Enlace *en, const char *completo) {
    wchar_t *w = nome_exato(en, completo);
    if (!w) return 1;
    DWORD a = GetFileAttributesW(w);   /* de um atalho, os do próprio atalho */
    xfree(en, w);
    return a != INVALID_FILE_ATTRIBUTES;
}
/* Um caminho de rede só é tocado se estiver em uma pasta autorizada: a tentativa já enviaria as credenciais do usuário ao servidor.
   Dispositivos ("\\.\NUL") e fluxos ("a.txt:oculto") são sempre recusados, e também os nomes que o Windows não aceita em um arquivo comum:
   por nome_exato() eles seriam criados, e depois o usuário não conseguiria apagar. */
static int nome_reservado(const char *s, size_t n) {
    static const char *const NOMES[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    if (n && (s[n - 1] == ' ' || s[n - 1] == '.')) return 1;
    size_t base = 0;
    while (base < n && s[base] != '.') base++;
    while (base && s[base - 1] == ' ') base--;
    for (size_t i = 0; i < sizeof NOMES / sizeof *NOMES; i++) if (strlen(NOMES[i]) == base && _strnicmp(s, NOMES[i], base) == 0) return 1;
    /* COM1 a COM9 e LPT1 a LPT9, também com ¹, ² e ³ */
    return base >= 4 && base <= 5 && (_strnicmp(s, "COM", 3) == 0 || _strnicmp(s, "LPT", 3) == 0) && (base == 5 ? (unsigned char)s[3] == 0xC2 : isdigit((unsigned char)s[3]));
}
static int pode_tocar(const Permissoes *p, const char *completo) {
    for (const char *s = completo; *s; ) {
        size_t n = strcspn(s, "\\");
        if (nome_reservado(s, n)) return 0;
        s += n + (s[n] != 0);
    }
    if (completo[0] != '\\' || completo[1] != '\\') return completo[0] && !strchr(completo + 2, ':');
    if (strchr(completo, ':')) return 0;
    for (int i = 0; i < p->n; i++) {
        const char *rede = p->pastas[i];
        if (_strnicmp(rede, "\\\\?\\UNC\\", 8) != 0) continue;
        rede += 8;
        size_t n = strlen(rede);
        if (_strnicmp(rede, completo + 2, n) == 0 && (!completo[2 + n] || completo[2 + n] == '\\' || rede[n - 1] == '\\')) return 1;
    }
    return 0;
}
#else
#define SEPARADOR '/'
#define MENOR_RAIZ 0   /* um caminho relativo parte de "." */
static char *caminho_completo(Enlace *en, const char *caminho) { return *caminho ? xstrdup(en, caminho) : NULL; }
static char *caminho_real(Enlace *en, const char *completo) {
    char real[PATH_MAX];
    return realpath(completo, real) ? xstrdup(en, real) : NULL;
}
static int existe(Enlace *en, const char *completo) {
    (void)en;
    struct stat st;
    return lstat(completo, &st) == 0;
}
static int pode_tocar(const Permissoes *p, const char *completo) { (void)p; (void)completo; return 1; }
#endif

/* o caminho real de um arquivo que ainda não existe é o da pasta mais próxima que existe, mais o resto. NULL = não dá para saber */
static char *resolver(Enlace *en, const Permissoes *p, const char *caminho) {
    char *completo = caminho_completo(en, caminho), *real = NULL;
    if (!completo) return NULL;
    if (!pode_tocar(p, completo)) { xfree(en, completo); return NULL; }
    size_t fim = strlen(completo);
    const char *resto = "";
    char *parte = xstrdup(en, completo);
    for (;;) {
        real = caminho_real(en, parte);
        if (real || existe(en, parte)) break;   /* existe e não tem caminho real: um atalho quebrado, por exemplo */
        while (fim > 0 && completo[fim - 1] == SEPARADOR) fim--;
        while (fim > 0 && completo[fim - 1] != SEPARADOR) fim--;
        resto = completo + fim;
        size_t pasta = fim;
        while (pasta > 1 && completo[pasta - 1] == SEPARADOR && completo[pasta - 2] != ':') pasta--;
        if ((int64_t)pasta < MENOR_RAIZ) break;   /* uma unidade ou um servidor que não existe */
        if (pasta == 0) { if (parte[0] == '.' && !parte[1]) break; strcpy(parte, "."); }   /* 'parte' não está vazia: cabe */
        else { memcpy(parte, completo, pasta); parte[pasta] = 0; }
        fim = pasta;
    }
    xfree(en, parte);
    for (const char *s = resto; real && *s; s++)   /* ".." depois de uma pasta que não existe */
        if (s[0] == '.' && s[1] == '.' && (s == resto || s[-1] == SEPARADOR) && (!s[2] || s[2] == SEPARADOR)) { xfree(en, real); real = NULL; }
    if (real && *resto) {
        size_t n = strlen(real), r = strlen(resto);
        char *junto = xmalloc(en, n + r + 2);
        memcpy(junto, real, n);
        if (junto[n - 1] != SEPARADOR) junto[n++] = SEPARADOR;
        memcpy(junto + n, resto, r + 1);
        xfree(en, real);
        real = junto;
        /* a primeira parte do resto não existe, ou não seria resto. Se existe, a pasta achada não é a do caminho pedido */
        char *barra = strchr(junto + n, SEPARADOR);
        if (barra) *barra = 0;
        int engano = existe(en, junto);
        if (barra) *barra = SEPARADOR;
        if (engano) { xfree(en, real); real = NULL; }
    }
    xfree(en, completo);
    return real;
}
static int autorizado(const Permissoes *p, const char *real) {
    for (int i = 0; i < p->n; i++) {
        size_t n = strlen(p->pastas[i]);
        if (strncmp(p->pastas[i], real, n) == 0 && (!real[n] || real[n] == SEPARADOR || p->pastas[i][n - 1] == SEPARADOR)) return 1;
    }
    return 0;
}

static void autorizar(Enlace *en, Permissoes *p, const char *pasta) {
    char *completo = caminho_completo(en, pasta), *real = completo ? caminho_real(en, completo) : NULL;
    if (!real) {
        escrever_erros(en, "erro: não foi possível encontrar a pasta autorizada '%s'\n", pasta);
        encerrar(en, 2);
    }
    xfree(en, completo);
    CRESCER(p->pastas, p->n, p->cap);
    p->pastas[p->n++] = real;
}
void aplicar_permissoes(Enlace *en, const LimitesDeUso *l, const char *arquivo) {
    if (!l || !l->restrito) return;
    for (int i = 0; i < l->n_ler; i++) autorizar(en, &en->pode[LER], l->ler[i]);
    for (int i = 0; i < l->n_gravar; i++) autorizar(en, &en->pode[GRAVAR], l->gravar[i]);
    for (int i = 0; i < l->n_ler; i++) autorizar(en, &en->pode[IMPORTAR], l->ler[i]);
    en->restrito = 1;
    /* os módulos do programa vêm da pasta dele, se ele veio de um arquivo, ou das que ele pode ler */
    if (!arquivo) return;
    char *pasta = xstrdup(en, arquivo);
    size_t n = strlen(pasta);
    while (n > 0 && pasta[n - 1] != '/' && pasta[n - 1] != SEPARADOR && pasta[n - 1] != ':') n--;
    pasta[n] = 0;
    char *completo = caminho_completo(en, n ? pasta : "."), *real = completo ? caminho_real(en, completo) : NULL;
    if (real) { CRESCER(en->pode[IMPORTAR].pastas, en->pode[IMPORTAR].n, en->pode[IMPORTAR].cap); en->pode[IMPORTAR].pastas[en->pode[IMPORTAR].n++] = real; }
    xfree(en, completo);   /* sem a pasta, o próprio programa não abre, e o erro é o dele */
    xfree(en, pasta);
}
/* Abre, se quem executa autorizou. '*negado' separa a falta de permissão de um arquivo que não abre. */
FILE *abrir_autorizado(Enlace *en, const char *caminho, Acesso acesso, int *negado) {
    const char *como = acesso == GRAVAR ? "wb" : "rb";
    *negado = 0;
    if (!en->restrito) return abrir_arquivo(en, caminho, como);
    char *real = resolver(en, &en->pode[acesso], caminho);
    *negado = !real || !autorizado(&en->pode[acesso], real);
    FILE *f = *negado ? NULL : abrir_arquivo(en, real, como);
    xfree(en, real);
    return f;
}
