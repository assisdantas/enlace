/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Que arquivos o programa pode abrir (D65). */

#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1   /* O_PATH */
#endif
#include "enlace.h"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <winternl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* A comparação é entre caminhos reais, dados pelo sistema: sem "..", sem atalhos e sem nomes curtos do Windows. Mas um caminho conferido é só
   um texto: outro processo pode trocar uma pasta por um atalho, ou mover a autorizada, antes de ele ser usado (D72). Por isso o arquivo é
   aberto a partir da pasta autorizada, já aberta e reconhecida pela identidade que o sistema dá a ela, e nenhum atalho é seguido dali em
   diante. Nada é criado nem apagado antes disso. testes/trocas.c faz as trocas em cada ponto. */

#ifdef _WIN32
#define SEPARADOR '\\'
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
static int identidade(HANDLE h, Identidade *id) {
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(h, &i)) return 0;
    *id = (Identidade){ i.dwVolumeSerialNumber, (uint64_t)i.nFileIndexHigh << 32 | i.nFileIndexLow };
    return 1;
}
static int identificar(Enlace *en, PastaAutorizada *p) {
    wchar_t *w = nome_exato(en, p->caminho);
    HANDLE h = w ? CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
    xfree(en, w);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = identidade(h, &p->id);
    CloseHandle(h);
    return ok;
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
        const char *rede = p->pastas[i].caminho;
        if (_strnicmp(rede, "\\\\?\\UNC\\", 8) != 0) continue;
        rede += 8;
        size_t n = strlen(rede);
        if (_strnicmp(rede, completo + 2, n) == 0 && (!completo[2 + n] || completo[2 + n] == '\\' || rede[n - 1] == '\\')) return 1;
    }
    return 0;
}

/* o que foi aberto está mesmo em 'esperado'? */
static int esta_em(HANDLE h, const wchar_t *esperado, size_t n) {
    wchar_t real[4096];
    DWORD m = GetFinalPathNameByHandleW(h, real, 4096, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    return m == n && m < 4096 && memcmp(real, esperado, n * sizeof *real) == 0;
}
/* Abre 'nome' dentro da pasta já aberta. Pelo caminho não serviria: uma pasta vazia pode virar um atalho mesmo enquanto está aberta, e
   só por aqui o Windows não o segue. */
static HANDLE abrir_dentro(HANDLE pasta, const wchar_t *nome, int gravar, int seguir) {
    typedef NTSTATUS (NTAPI *Criar)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, PLARGE_INTEGER, ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);
    Criar criar = (Criar)(void (*)(void))GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateFile");
    size_t n = wcslen(nome) * sizeof *nome;
    if (!criar || n > 0xFFF0) return INVALID_HANDLE_VALUE;
    UNICODE_STRING s = { (USHORT)n, (USHORT)n, (PWSTR)(uintptr_t)nome };
    OBJECT_ATTRIBUTES o;
    InitializeObjectAttributes(&o, &s, OBJ_CASE_INSENSITIVE, pasta, NULL);
    IO_STATUS_BLOCK io;
    HANDLE h;
    enum { ABRIR = 1, ABRIR_OU_CRIAR = 3, SINCRONO = 0x20, NAO_PASTA = 0x40, O_PROPRIO_ATALHO = 0x200000 };
    NTSTATUS r = criar(&h, (gravar ? GENERIC_WRITE : GENERIC_READ) | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &o, &io, NULL, FILE_ATTRIBUTE_NORMAL,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, gravar && !seguir ? ABRIR_OU_CRIAR : ABRIR, SINCRONO | NAO_PASTA | (seguir ? 0 : O_PROPRIO_ATALHO), NULL, 0);
    return r >= 0 ? h : INVALID_HANDLE_VALUE;
}
/* 'real' está em 'p', pelo texto. Sem pedir memória enquanto há algo aberto. '*negado' = alguém mudou o que está nesse caminho. */
static FILE *abrir_em(Enlace *en, const PastaAutorizada *p, const char *real, Acesso acesso, int *negado) {
    int gravar = acesso == GRAVAR;
    HANDLE base = INVALID_HANDLE_VALUE, pasta = INVALID_HANDLE_VALUE, h = INVALID_HANDLE_VALUE;
    Identidade id;
    wchar_t *raiz = nome_exato(en, p->caminho), *caminho = nome_exato(en, real), *dela = nome_exato(en, real);
    if (!raiz || !caminho || !dela) goto fim;
    size_t n = wcslen(caminho), corte = n;
    while (corte > 0 && caminho[corte - 1] != L'\\') corte--;
    const wchar_t *nome = caminho + corte;
    size_t n_dela = corte && caminho[corte - 1] == L'\\' && !(corte > 1 && caminho[corte - 2] == L':') ? corte - 1 : corte;   /* "C:\" fica com a barra */
    dela[n_dela] = 0;
    /* enquanto 'base' está aberta sem FILE_SHARE_DELETE, ninguém a move, nem as de cima */
    for (int k = 0; base == INVALID_HANDLE_VALUE && k < 20; k++) {
        if (k) Sleep(1);   /* outro programa pode estar com ela, só por um instante */
        base = CreateFileW(raiz, FILE_TRAVERSE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (base == INVALID_HANDLE_VALUE && GetLastError() != ERROR_SHARING_VIOLATION) break;
    }
    if (base == INVALID_HANDLE_VALUE || !identidade(base, &id) || id.disco != p->id.disco || id.arquivo != p->id.arquivo) { *negado = 1; goto fim; }
    if (wcscmp(raiz, caminho) == 0) {   /* foi autorizado um arquivo, e não uma pasta */
        h = CreateFileW(caminho, (gravar ? GENERIC_WRITE : GENERIC_READ), FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    } else {
        pasta = CreateFileW(dela, FILE_TRAVERSE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (pasta == INVALID_HANDLE_VALUE) goto fim;
        if (!esta_em(pasta, dela, n_dela)) { *negado = 1; goto fim; }
        h = abrir_dentro(pasta, nome, gravar, !gravar);
        FILE_ATTRIBUTE_TAG_INFO t;
        if (h != INVALID_HANDLE_VALUE && gravar && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &t, sizeof t) && t.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            CloseHandle(h);   /* um atalho é recusado abaixo; um arquivo guardado na nuvem precisa ser aberto do jeito comum */
            h = abrir_dentro(pasta, nome, 1, 1);
        }
    }
    if (h != INVALID_HANDLE_VALUE && !esta_em(h, caminho, n)) { *negado = 1; CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    if (h != INVALID_HANDLE_VALUE && gravar) SetEndOfFile(h);   /* só agora o conteúdo antigo pode sair */
fim:
    if (pasta != INVALID_HANDLE_VALUE) CloseHandle(pasta);
    if (base != INVALID_HANDLE_VALUE) CloseHandle(base);
    if (h != INVALID_HANDLE_VALUE) {
        int fd = _open_osfhandle((intptr_t)h, (gravar ? _O_WRONLY : _O_RDONLY) | _O_BINARY);
        if (fd < 0) CloseHandle(h);
        else if (!(en->arquivo_aberto = _fdopen(fd, gravar ? "wb" : "rb"))) _close(fd);
    }
    xfree(en, raiz); xfree(en, caminho); xfree(en, dela);
    return en->arquivo_aberto;
}
#else
#define SEPARADOR '/'
static char *caminho_completo(Enlace *en, const char *caminho) { return *caminho ? xstrdup(en, caminho) : NULL; }
static char *caminho_real(Enlace *en, const char *completo) {
    char real[PATH_MAX];
    return realpath(completo, real) ? xstrdup(en, real) : NULL;
}
static int identificar(Enlace *en, PastaAutorizada *p) {
    (void)en;
    struct stat st;
    if (stat(p->caminho, &st) != 0) return 0;
    p->id = (Identidade){ (uint64_t)st.st_dev, (uint64_t)st.st_ino };
    return 1;
}
static int existe(Enlace *en, const char *completo) {
    (void)en;
    struct stat st;
    return lstat(completo, &st) == 0;
}
static int pode_tocar(const Permissoes *p, const char *completo) { (void)p; (void)completo; return 1; }

/* uma pasta em que se pode passar, mas que não se pode listar, só abre com O_PATH */
#ifdef O_PATH
#define SO_PASSAR O_PATH
#else
#define SO_PASSAR O_RDONLY
#endif
/* 'real' está em 'p', pelo texto. Desce da pasta autorizada até o arquivo, uma parte de cada vez, sem seguir atalhos: um caminho real não
   tem nenhum, e um que apareça foi posto ali depois. '*negado' = alguém mudou o que está nesse caminho. */
static FILE *abrir_em(Enlace *en, const PastaAutorizada *p, const char *real, Acesso acesso, int *negado) {
    const int modo = acesso == GRAVAR ? O_WRONLY | O_CREAT : O_RDONLY;
    char *partes = xstrdup(en, real + strlen(p->caminho)), *parte = partes;   /* nada pede memória enquanto há algo aberto */
    struct stat st;
    while (*parte == '/') parte++;
    int arquivo_so = !*parte;   /* foi autorizado um arquivo, e não uma pasta */
    int aqui = open(p->caminho, (arquivo_so ? modo & ~O_CREAT : SO_PASSAR | O_DIRECTORY) | O_NOFOLLOW | O_CLOEXEC);
    if (aqui < 0 || fstat(aqui, &st) != 0 || (uint64_t)st.st_dev != p->id.disco || (uint64_t)st.st_ino != p->id.arquivo) {
        *negado = !(arquivo_so && aqui < 0);
        if (aqui >= 0) close(aqui);
        aqui = -1;
    }
    while (aqui >= 0 && !arquivo_so) {
        char *barra = strchr(parte, '/');
        if (barra) *barra = 0;
        int dentro = openat(aqui, parte, (barra ? SO_PASSAR | O_DIRECTORY : modo) | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (dentro < 0 && fstatat(aqui, parte, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode)) *negado = 1;
        close(aqui);
        aqui = dentro;
        if (!barra) break;
        parte = barra + 1;
        while (*parte == '/') parte++;
    }
    /* só agora o conteúdo antigo pode sair; um dispositivo não tem tamanho, e a recusa dele não importa */
    if (aqui >= 0 && acesso == GRAVAR && fstat(aqui, &st) == 0 && S_ISREG(st.st_mode) && ftruncate(aqui, 0) != 0) { close(aqui); aqui = -1; }
    if (aqui >= 0 && !(en->arquivo_aberto = fdopen(aqui, acesso == GRAVAR ? "wb" : "rb"))) close(aqui);
    xfree(en, partes);
    return en->arquivo_aberto;
}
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
#ifdef _WIN32
        if (pasta < strlen("C:\\")) break;   /* uma unidade ou um servidor que não existe */
#endif
        if (pasta == 0) { if (parte[0] == '.' && !parte[1]) break; strcpy(parte, "."); }   /* um caminho relativo parte de "."; 'parte' não está vazia: cabe */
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
/* a pasta autorizada em que 'real' está, ou NULL */
static const PastaAutorizada *autorizado(const Permissoes *p, const char *real) {
    for (int i = 0; i < p->n; i++) {
        const char *pasta = p->pastas[i].caminho;
        size_t n = strlen(pasta);
        if (strncmp(pasta, real, n) == 0 && (!real[n] || real[n] == SEPARADOR || pasta[n - 1] == SEPARADOR)) return &p->pastas[i];
    }
    return NULL;
}

/* 0 se ela não existir */
static int autorizar_se_existe(Enlace *en, Permissoes *p, const char *pasta) {
    char *completo = caminho_completo(en, pasta);
    PastaAutorizada nova = { .caminho = completo ? caminho_real(en, completo) : NULL };
    xfree(en, completo);
    if (!nova.caminho || !identificar(en, &nova)) return 0;
    CRESCER(p->pastas, p->n, p->cap);
    p->pastas[p->n++] = nova;
    return 1;
}
static void autorizar(Enlace *en, Permissoes *p, const char *pasta) {
    if (!autorizar_se_existe(en, p, pasta)) {
        escrever_erros(en, "erro: não foi possível encontrar a pasta autorizada '%s'\n", pasta);
        encerrar(en, 2);
    }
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
    autorizar_se_existe(en, &en->pode[IMPORTAR], n ? pasta : ".");   /* sem a pasta, o próprio programa não abre, e o erro é o dele */
    xfree(en, pasta);
}
/* Abre, se quem executa autorizou. '*negado' separa a falta de permissão de um arquivo que não abre. */
static FILE *abrir_real(Enlace *en, const char *real, Acesso acesso, int *negado) {
    const PastaAutorizada *p = real ? autorizado(&en->pode[acesso], real) : NULL;
    *negado = !p;
    en->arquivo_aberto = NULL;
    return p ? abrir_em(en, p, real, acesso, negado) : NULL;
}
FILE *abrir_autorizado(Enlace *en, const char *caminho, Acesso acesso, int *negado) {
    *negado = 0;
    if (!en->restrito) return abrir_arquivo(en, caminho, acesso == GRAVAR ? "wb" : "rb");
    char *real = resolver(en, &en->pode[acesso], caminho);
    FILE *f = abrir_real(en, real, acesso, negado);
    xfree(en, real);
    return f;
}

/* ---------------- identidade dos módulos (D70) ----------------
   Um módulo é o caminho real do arquivo. O que é aberto é esse caminho, e não o que foi escrito: com restrição, nenhum atalho posto depois
   é seguido (ver abrir_em). */

/* O caminho real, como o sistema o escreve, ou o inteiro, se o arquivo não existir. NULL = não dá para saber, ou é '*negado'. */
char *identificar_arquivo(Enlace *en, const char *caminho, int importado, int *negado) {
    *negado = 0;
    if (importado && en->restrito) {
        char *real = resolver(en, &en->pode[IMPORTAR], caminho);
        *negado = !real || !autorizado(&en->pode[IMPORTAR], real);
        return real;
    }
    char *completo = caminho_completo(en, caminho), *real = completo ? caminho_real(en, completo) : NULL;
    if (!real) return completo;
    xfree(en, completo);
    return real;
}
FILE *abrir_modulo(Enlace *en, const char *real, int *negado) {
    *negado = 0;
    return en->restrito ? abrir_real(en, real, IMPORTAR, negado) : abrir_arquivo(en, real, "rb");
}
/* o mesmo caminho, escrito como nos programas: com '/', e sem o "\\?\" do Windows */
char *caminho_limpo(Enlace *en, const char *real) {
#ifdef _WIN32
    int rede = strncmp(real, "\\\\?\\UNC\\", 8) == 0;
    char *limpo = xstrdup(en, real + (rede ? 6 : strncmp(real, "\\\\?\\", 4) == 0 ? 4 : 0));
    for (char *c = limpo; *c; c++) if (*c == '\\') *c = '/';
    if (rede) limpo[0] = '/';
    return limpo;
#else
    return xstrdup(en, real);
#endif
}
/* a partir da raiz, só pelo texto; NULL se não der */
char *caminho_inteiro(Enlace *en, const char *caminho) {
#ifdef _WIN32
    char *completo = caminho_completo(en, caminho), *limpo = completo ? caminho_limpo(en, completo) : NULL;
    xfree(en, completo);
    return limpo;
#else
    char aqui[PATH_MAX];
    if (*caminho == '/') return xstrdup(en, caminho);
    if (!getcwd(aqui, sizeof aqui)) return NULL;
    size_t n = strlen(aqui) + strlen(caminho) + 2;
    char *r = xmalloc(en, n);
    snprintf(r, n, "%s/%s", aqui, caminho);
    return r;
#endif
}
