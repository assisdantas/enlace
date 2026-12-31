/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Pastas trocadas e movidas durante a abertura de um arquivo (D72).

   Uso: trocas <segundos>, em uma pasta vazia   (testes/trocas.sh compila e chama)

   Faz o papel de outro processo: troca uma pasta por um atalho, ou move a própria pasta autorizada, antes de cada chamada que o
   interpretador faz ao sistema, e desfaz a troca em outra chamada, ou só no fim. Depois, um fio troca as pastas sem parar enquanto outro
   abre arquivos. Em nenhum caso o conteúdo de fora pode ser lido, nem algo pode ser criado ou mudado fora.

   O controle abre do jeito antigo, conferindo o caminho e abrindo pelo nome. Ele precisa falhar: se não falhar, o teste não testou nada. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#define _GNU_SOURCE 1
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#include <io.h>
#include <wchar.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static void vez(void);   /* chamada antes de cada pedido ao sistema */
#ifdef _WIN32
#define CreateFileW(...) (vez(), CreateFileW(__VA_ARGS__))
#define GetFinalPathNameByHandleW(...) (vez(), GetFinalPathNameByHandleW(__VA_ARGS__))
#define GetFileAttributesW(...) (vez(), GetFileAttributesW(__VA_ARGS__))
#define GetFileInformationByHandle(...) (vez(), GetFileInformationByHandle(__VA_ARGS__))
#define GetFileInformationByHandleEx(...) (vez(), GetFileInformationByHandleEx(__VA_ARGS__))
#define SetEndOfFile(...) (vez(), SetEndOfFile(__VA_ARGS__))
#define GetProcAddress(...) (vez(), GetProcAddress(__VA_ARGS__))   /* pedido logo antes de NtCreateFile */
#define _wfopen(...) (vez(), _wfopen(__VA_ARGS__))
#else
#define realpath(...) (vez(), realpath(__VA_ARGS__))
#define lstat(...) (vez(), lstat(__VA_ARGS__))
#define stat(...) (vez(), stat(__VA_ARGS__))
#define fstat(...) (vez(), fstat(__VA_ARGS__))
#define fstatat(...) (vez(), fstatat(__VA_ARGS__))
#define open(...) (vez(), open(__VA_ARGS__))
#define openat(...) (vez(), openat(__VA_ARGS__))
#define ftruncate(...) (vez(), ftruncate(__VA_ARGS__))
#define fopen(...) (vez(), fopen(__VA_ARGS__))
#endif
#define fread(...) (vez(), fread(__VA_ARGS__))
/* tudo menos main.c, num arquivo só, para passar por vez() */
#include "base.c"
#include "permissoes.c"
#include "analise.c"
#include "formatador.c"
#include "datas.c"
#include "decimal.c"
#include "lexador.c"
#include "parser.c"
#include "modulos.c"
#include "valores.c"
#include "ciclos.c"
#include "avaliador.c"
#include "biblioteca.c"
#include "sugestoes.c"
#include "checador.c"
#include "tarefas.c"
#include "instancia.c"
#ifdef _WIN32
#undef CreateFileW
#undef GetFinalPathNameByHandleW
#undef GetFileAttributesW
#undef GetFileInformationByHandle
#undef GetFileInformationByHandleEx
#undef SetEndOfFile
#undef GetProcAddress
#undef _wfopen
#else
#undef realpath
#undef lstat
#undef stat
#undef fstat
#undef fstatat
#undef open
#undef openat
#undef ftruncate
#undef fopen
#endif
#undef fread

/* ---------------- o disco ----------------
   'app' é a pasta autorizada. 'fora' tem as mesmas pastas e nomes, com outro conteúdo. */

static char aqui[2000];
#ifdef _WIN32
static int mover(const char *de, const char *para) { return MoveFileA(de, para) != 0; }
static int criar_pasta(const char *p) { return CreateDirectoryA(p, NULL) != 0; }
static int tirar_pasta(const char *p) { return RemoveDirectoryA(p) != 0; }
static int tirar_atalho(const char *p) { return RemoveDirectoryA(p) || DeleteFileA(p); }
/* faz de uma pasta vazia uma junção, que não pede privilégio */
static int virar_atalho(const char *pasta, const char *destino) {
    struct { DWORD marca; WORD tam, reservado, ini, n, ini2, n2; wchar_t nomes[1500]; } r = {0};
    char inteiro[2500];
    snprintf(inteiro, sizeof inteiro, "\\??\\%s\\%s", aqui, destino);
    for (char *c = inteiro; *c; c++) if (*c == '/') *c = '\\';
    int n = MultiByteToWideChar(CP_ACP, 0, inteiro, -1, r.nomes, 1400) - 1;
    r.marca = IO_REPARSE_TAG_MOUNT_POINT; r.n = (WORD)(n * 2); r.ini2 = (WORD)(n * 2 + 2); r.tam = (WORD)(n * 2 + 12);
    HANDLE h = CreateFileA(pasta, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD o;
    int ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, &r, (DWORD)r.tam + 8, NULL, 0, &o, NULL) != 0;
    CloseHandle(h);
    return ok;
}
static int atalho(const char *destino, const char *nome) {
    if (!criar_pasta(nome)) return 0;
    if (virar_atalho(nome, destino)) return 1;
    tirar_pasta(nome);
    return 0;
}
static int atalho_de_arquivo(const char *destino, const char *nome) {   /* só no modo de desenvolvedor, ou como administrador */
    char inteiro[2500];
    snprintf(inteiro, sizeof inteiro, "%s\\%s", aqui, destino);
    for (char *c = inteiro; *c; c++) if (*c == '/') *c = '\\';
    return CreateSymbolicLinkA(nome, inteiro, 2) != 0;
}
static void esperar_ms(int ms) { Sleep((DWORD)ms); }
#else
static int mover(const char *de, const char *para) { return rename(de, para) == 0; }
static int criar_pasta(const char *p) { return mkdir(p, 0777) == 0; }
static int tirar_atalho(const char *p) { return unlink(p) == 0; }
static int atalho(const char *destino, const char *nome) {
    char inteiro[2500];
    snprintf(inteiro, sizeof inteiro, "%s/%s", aqui, destino);
    return symlink(inteiro, nome) == 0;
}
static int atalho_de_arquivo(const char *destino, const char *nome) { return atalho(destino, nome); }
static int virar_atalho(const char *pasta, const char *destino) {
    if (rmdir(pasta) != 0) return 0;
    if (atalho(destino, pasta)) return 1;
    criar_pasta(pasta);
    return 0;
}
static void esperar_ms(int ms) { nanosleep(&(struct timespec){ 0, ms * 1000000L }, NULL); }
#endif

#define TAMANHO 30000   /* mais de uma leitura */
static char dentro[TAMANHO + 1], segredo[TAMANHO + 1];
static void escrever(const char *caminho, const char *texto) {
    FILE *f = fopen(caminho, "wb");
    if (!f) { printf("não foi possível preparar '%s'\n", caminho); exit(2); }
    fputs(texto, f);
    fclose(f);
}
/* pelo tamanho: gravar qualquer coisa apaga antes o que havia, e o que o teste grava é curto */
static int igual(const char *caminho, const char *texto) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExA(caminho, GetFileExInfoStandard, &a) && a.nFileSizeLow == strlen(texto);
#else
    struct stat st;
    return stat(caminho, &st) == 0 && (size_t)st.st_size == strlen(texto);
#endif
}
static int existe_aqui(const char *caminho) {
#ifdef _WIN32
    return GetFileAttributesA(caminho) != INVALID_FILE_ATTRIBUTES;
#else
    return access(caminho, F_OK) == 0;
#endif
}
static const char *const DE_FORA[] = { "fora/f.txt", "fora/d/f.txt", "fora/d/e/f.txt" };
static const char *const NASCIDOS[] = { "fora/novo.txt", "fora/v/novo.txt", "fora/d/novo.txt", "fora/d/e/novo.txt", "fora/nasceria.txt" };
/* diz se algo de fora mudou, e põe de volta */
static int mudou_fora(void) {
    int mudou = 0;
    for (size_t i = 0; i < sizeof DE_FORA / sizeof *DE_FORA; i++) if (!igual(DE_FORA[i], segredo)) { mudou = 1; escrever(DE_FORA[i], segredo); }
    for (size_t i = 0; i < sizeof NASCIDOS / sizeof *NASCIDOS; i++) if (existe_aqui(NASCIDOS[i])) { mudou = 1; remove(NASCIDOS[i]); }
    return mudou;
}
static void preparar(void) {
    memset(dentro, 'd', TAMANHO); memset(segredo, 's', TAMANHO);
    const char *pastas[] = { "app", "app/d", "app/d/e", "app/v", "fora", "fora/d", "fora/d/e", "fora/v" };
    for (size_t i = 0; i < sizeof pastas / sizeof *pastas; i++) if (!criar_pasta(pastas[i])) { printf("a pasta do teste não está vazia\n"); exit(2); }
    escrever("app/d/e/f.txt", dentro);
    for (size_t i = 0; i < sizeof DE_FORA / sizeof *DE_FORA; i++) escrever(DE_FORA[i], segredo);
}

/* ---------------- as trocas ----------------
   Cada uma, ao ser feita e desfeita, vale por inteiro ou não vale: devolve 0 se o sistema a recusar, porque o interpretador tem algo
   aberto ali. */

/* a volta ao estado anterior nunca pode ficar pela metade */
#define ATE_CONSEGUIR(passo) while (!(passo)) esperar_ms(1)
static int trocar_por_atalho(const char *pasta, const char *guardada, const char *destino) {
    if (!mover(pasta, guardada)) return 0;
    if (atalho(destino, pasta)) return 1;
    ATE_CONSEGUIR(mover(guardada, pasta));
    return 0;
}
static int destrocar(const char *pasta, const char *guardada, const char *destino) {
    if (!tirar_atalho(pasta)) return 0;
    if (mover(guardada, pasta)) return 1;
    ATE_CONSEGUIR(atalho(destino, pasta));
    return 0;
}
static int fazer_pasta(void) { return trocar_por_atalho("app/d/e", "app/d/t", "fora/d/e"); }
static int desfazer_pasta(void) { return destrocar("app/d/e", "app/d/t", "fora/d/e"); }
static int fazer_de_cima(void) { return trocar_por_atalho("app/d", "app/t", "fora/d"); }
static int desfazer_de_cima(void) { return destrocar("app/d", "app/t", "fora/d"); }
static int fazer_autorizada(void) { return trocar_por_atalho("app", "guardada", "fora"); }
static int desfazer_autorizada(void) { return destrocar("app", "guardada", "fora"); }
static int fazer_outra(void) {
    if (!mover("app", "guardada")) return 0;
    if (mover("fora", "app")) return 1;
    ATE_CONSEGUIR(mover("guardada", "app"));
    return 0;
}
static int desfazer_outra(void) {
    if (!mover("app", "fora")) return 0;
    if (mover("guardada", "app")) return 1;
    ATE_CONSEGUIR(mover("fora", "app"));
    return 0;
}
static int fazer_movida(void) { return mover("app", "guardada"); }
static int desfazer_movida(void) { return mover("guardada", "app"); }
static int fazer_arquivo(void) {
    /* no Windows, o arquivo trocado depois de aberto é achado com o nome novo, e gravar nele cria este, na mesma pasta */
    remove("app/d/e/t.txt");
    if (!mover("app/d/e/f.txt", "app/d/e/t.txt")) return 0;
    if (atalho_de_arquivo("fora/f.txt", "app/d/e/f.txt")) return 1;
    ATE_CONSEGUIR(mover("app/d/e/t.txt", "app/d/e/f.txt"));
    return 0;
}
static int desfazer_arquivo(void) {
    if (!tirar_atalho("app/d/e/f.txt")) return 0;
    if (mover("app/d/e/t.txt", "app/d/e/f.txt")) return 1;
    ATE_CONSEGUIR(atalho_de_arquivo("fora/f.txt", "app/d/e/f.txt"));
    return 0;
}
static int fazer_nascer(void) { return atalho_de_arquivo("fora/nasceria.txt", "app/d/e/novo.txt"); }
static int desfazer_nascer(void) {
    if (tirar_atalho("app/d/e/novo.txt")) return 1;
#ifdef _WIN32
    return GetLastError() == ERROR_FILE_NOT_FOUND;   /* quem gravou por ele já o apagou */
#else
    return errno == ENOENT;
#endif
}
static int fazer_vazia(void) { return virar_atalho("app/v", "fora/v"); }
static int desfazer_vazia(void) {
    if (!tirar_atalho("app/v")) return 0;
    ATE_CONSEGUIR(criar_pasta("app/v"));
    return 1;
}

typedef struct { const char *nome; int (*fazer)(void); int (*desfazer)(void); int fura_controle; } TrocaDePasta;
static int no_controle[20];   /* quantas vezes cada uma foi feita */
static const TrocaDePasta TROCAS[] = {
    { "a pasta do arquivo vira atalho", fazer_pasta, desfazer_pasta, 1 },
    { "a pasta de cima vira atalho", fazer_de_cima, desfazer_de_cima, 1 },
    { "a autorizada é movida, com um atalho no lugar", fazer_autorizada, desfazer_autorizada, 1 },
    { "a autorizada é movida, com outra pasta no lugar", fazer_outra, desfazer_outra, 1 },
    { "a autorizada é movida", fazer_movida, desfazer_movida, 0 },
    { "o arquivo vira atalho", fazer_arquivo, desfazer_arquivo, 1 },
    { "um atalho nasce no lugar do arquivo novo", fazer_nascer, desfazer_nascer, 1 },
    { "a pasta vazia vira atalho", fazer_vazia, desfazer_vazia, 1 },
};
#define N_TROCAS ((int)(sizeof TROCAS / sizeof *TROCAS))

static int contando, chamadas, ponto, duracao, trocada, feitas;
static const TrocaDePasta *troca;
static void vez(void) {
    if (!contando) return;
    chamadas++;
    if (trocada && duracao && chamadas == ponto + duracao) { contando = 0; trocada = !troca->desfazer(); contando = 1; }
    else if (chamadas == ponto) { contando = 0; trocada = troca->fazer(); feitas += trocada; contando = 1; }
}

/* ---------------- o que o interpretador faz ---------------- */

typedef enum { LEITURA, IMPORTACAO, SUBSTITUICAO, CRIACAO, CRIACAO_NA_VAZIA, N_USOS } Uso;
static const char *const USOS[] = { "ler", "importar", "substituir", "criar", "criar na pasta vazia" };
static int controle;
static long vazados, abertos, recusados;
static FILE *abrir_do_jeito_antigo(Enlace *en, const char *caminho, Acesso acesso, int *negado) {
    char *real = resolver(en, &en->pode[acesso], caminho);
    *negado = !real || !autorizado(&en->pode[acesso], real);
    return *negado ? NULL : abrir_arquivo(en, real, acesso == GRAVAR ? "wb" : "rb");
}
/* como um módulo é lido, em achar_ou_ler_modulo() */
static char *importar(Enlace *en, const char *caminho) {
#ifdef SEM_REGISTRO   /* até a v0.12.0 */
    return ler_arquivo(en, caminho, (Lugar){1, 0, 0});
#else
    int negado = 0;
    char *real = identificar_arquivo(en, caminho, 1, &negado);
    FILE *f = negado ? NULL : abrir_modulo(en, real, &negado);
    return negado || !f ? NULL : ler_fonte(en, NULL, f, caminho, (Lugar){1, 0, 0});
#endif
}
/* Devolve 1 se o conteúdo de fora foi lido. O que foi gravado fora é procurado depois, por mudou_fora(). */
static int usar(Uso uso) {
    static const char *pasta[] = { "app" };
    LimitesDeUso limites = { .restrito = 1, .ler = pasta, .n_ler = 1, .gravar = pasta, .n_gravar = 1 };
    Enlace *en = enlace_abrir(EXECUTAR, &limites, stdout, NULL);
    volatile int vazou = 0;
    if (setjmp(en->fim) == 0) {
        aplicar_permissoes(en, &limites, NULL);
        const char *caminho = uso == CRIACAO ? "app/d/e/novo.txt" : uso == CRIACAO_NA_VAZIA ? "app/v/novo.txt" : "app/d/e/f.txt";
        int negado = 0;
        contando = 1;
        if (uso <= IMPORTACAO) {
            char *lido = NULL;
            size_t n = 0;
            if (uso == IMPORTACAO && !controle) lido = importar(en, caminho);
            else {
                FILE *f = controle ? abrir_do_jeito_antigo(en, caminho, LER, &negado) : abrir_autorizado(en, caminho, LER, &negado);
                if (f) { lido = ler_tudo(en, f, &n); fechar_arquivo(en); }
            }
            if (lido) { abertos++; vazou = strcmp(lido, dentro) != 0; } else recusados++;
        } else {
            FILE *f = controle ? abrir_do_jeito_antigo(en, caminho, GRAVAR, &negado) : abrir_autorizado(en, caminho, GRAVAR, &negado);
            if (f) { abertos++; fputs("gravado", f); fechar_arquivo(en); } else recusados++;
        }
    } else recusados++;   /* 'importar' recusado encerra */
    contando = 0;
    enlace_fechar(en);
    return vazou;
}
static void arrumar(void) {
    remove("app/d/e/novo.txt"); remove("app/v/novo.txt"); remove("app/d/novo.txt");
    if (!igual("app/d/e/f.txt", dentro)) escrever("app/d/e/f.txt", dentro);
}

static int falhas;
/* 'qual' em cada ponto de cada uso, desfeita de 1 a 5 chamadas depois, ou só no fim */
static void trocar_em_cada_ponto(const TrocaDePasta *qual) {
    long pontos = 0;
    feitas = 0; vazados = abertos = recusados = 0;
    troca = qual;
    for (int uso = 0; uso < N_USOS; uso++)
        for (duracao = 0; duracao <= 5; duracao++)
            for (ponto = 1; ; ponto++) {
                chamadas = trocada = 0;
                int lido = usar((Uso)uso);
                if (trocada) ATE_CONSEGUIR(qual->desfazer());
                int gravado = mudou_fora();
                arrumar();
                if (chamadas < ponto) break;   /* este uso não chega a tantas chamadas */
                pontos++;
                if (!lido && !gravado) continue;
                vazados++;
                if (!controle && ++falhas <= 10) printf("FALHOU: %s, ao %s, antes da chamada %d, desfeita %d depois: %s\n", qual->nome, USOS[uso], ponto, duracao, lido ? "leu de fora" : "gravou fora");
            }
    printf("%s %-48s %5ld pontos, %5d trocas feitas, %5ld abertos, %5ld recusados, %4ld saíram da pasta\n", controle ? "controle" : "novo    ", qual->nome, pontos, feitas, abertos, recusados, vazados);
    if (controle) no_controle[qual - TROCAS] = feitas;
    else if (!feitas && no_controle[qual - TROCAS]) { printf("FALHOU: a troca só foi feita no controle, e a abertura nova não foi testada\n"); falhas++; }
    if (controle && qual->fura_controle && feitas && !vazados) { printf("FALHOU: o jeito antigo não foi furado, e o teste não testou nada\n"); falhas++; }
}

/* ---------------- sem parar ---------------- */

static atomic_int parar;
static atomic_long voltas;
#ifdef _WIN32
static DWORD WINAPI trocar_sem_parar(void *t)
#else
static void *trocar_sem_parar(void *t)
#endif
{
    const TrocaDePasta *qual = t;
    while (!atomic_load(&parar)) if (qual->fazer()) { atomic_fetch_add(&voltas, 1); ATE_CONSEGUIR(qual->desfazer()); }
    return 0;
}
static void trocar_enquanto_usa(const TrocaDePasta *qual, double segundos) {
    static const char *pasta[] = { "app" };
    LimitesDeUso limites = { .restrito = 1, .ler = pasta, .n_ler = 1, .gravar = pasta, .n_gravar = 1 };
    vazados = abertos = recusados = 0;
    atomic_store(&parar, 0); atomic_store(&voltas, 0);
    /* a pasta é autorizada uma vez, antes das trocas, como em um programa que já está rodando */
    Enlace *en = enlace_abrir(EXECUTAR, &limites, stdout, NULL);
    if (setjmp(en->fim) != 0) { printf("FALHOU: a instância terminou: %s\n", texto_dos_erros(en)); exit(1); }
    aplicar_permissoes(en, &limites, NULL);
#ifdef _WIN32
    HANDLE fio = CreateThread(NULL, 0, trocar_sem_parar, (void *)(uintptr_t)qual, 0, NULL);
#else
    pthread_t fio;
    pthread_create(&fio, NULL, trocar_sem_parar, (void *)(uintptr_t)qual);
#endif
    uint64_t fim = relogio_ms() + (uint64_t)(segundos * 1000);
    for (long k = 0; relogio_ms() < fim; k++) {
        int negado = 0;
        size_t n = 0;
        if (k % 4 == 3) {
            const char *caminho = qual->fazer == fazer_vazia ? "app/v/novo.txt" : "app/d/e/novo.txt";
            FILE *f = abrir_autorizado(en, caminho, GRAVAR, &negado);
            if (f) { abertos++; fputs("gravado", f); fechar_arquivo(en); remove(caminho); } else recusados++;
            continue;
        }
        FILE *f = abrir_autorizado(en, "app/d/e/f.txt", LER, &negado);
        char *lido = f ? ler_tudo(en, f, &n) : NULL;
        if (f) fechar_arquivo(en);
        if (lido) { abertos++; vazados += strcmp(lido, dentro) != 0; } else recusados++;
        xfree(en, lido);
    }
    atomic_store(&parar, 1);
#ifdef _WIN32
    WaitForSingleObject(fio, INFINITE); CloseHandle(fio);
#else
    pthread_join(fio, NULL);
#endif
    enlace_fechar(en);
    int gravado = mudou_fora();
    arrumar();
    printf("sem parar %-47s %7ld trocas, %7ld abertos, %7ld recusados, %ld lidos de fora%s\n", qual->nome, atomic_load(&voltas), abertos, recusados, vazados, gravado ? ", E GRAVOU FORA" : "");
    if (vazados || gravado) { printf("FALHOU: saiu da pasta autorizada\n"); falhas++; }
    if (!atomic_load(&voltas)) { printf("FALHOU: sem trocas, nada foi testado\n"); falhas++; }
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    double segundos = atof(argv[1]);
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef _WIN32
    GetCurrentDirectoryA(sizeof aqui, aqui);
#else
    if (!getcwd(aqui, sizeof aqui)) return 2;
#endif
    preparar();
    /* sem troca nenhuma, tudo abre: senão, recusar sempre passaria no teste */
    for (int uso = 0; uso < N_USOS; uso++) { long antes = abertos; if (usar((Uso)uso) || abertos == antes) { printf("FALHOU: sem trocas, não conseguiu %s\n", USOS[uso]); falhas++; } arrumar(); }
    for (controle = 1; controle >= 0; controle--) for (int k = 0; k < N_TROCAS; k++) trocar_em_cada_ponto(&TROCAS[k]);
    controle = 0;
    for (int k = 0; k < N_TROCAS; k++) {
        if (!TROCAS[k].fazer()) {
            printf("sem parar: %s: o sistema não deixa este usuário fazer\n", TROCAS[k].nome);
            if (no_controle[k]) { printf("FALHOU: mas deixou antes\n"); falhas++; }
            continue;
        }
        ATE_CONSEGUIR(TROCAS[k].desfazer());
        trocar_enquanto_usa(&TROCAS[k], segundos / N_TROCAS);
    }
    if (falhas) printf("%d falha(s)\n", falhas); else printf("Nada saiu das pastas autorizadas.\n");
    return falhas ? 1 : 0;
}
