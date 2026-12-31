/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Uma instância, do arquivo ao código de saída. */

#include "enlace.h"

/* Termina a instância, de qualquer ponto: volta para enlace_rodar(), que devolve o código. */
_Noreturn void encerrar(Enlace *en, int codigo_saida) {
    en->codigo = codigo_saida;
    if (!en->tarefa_atual) longjmp(en->fim, 1);
    en->encerrando = 1;   /* está na pilha da tarefa: quem encerra é o escalonador, na dele */
    for (;;) trocar_para_escalonador(en);
}

/* Lê e confere o programa, e deixa a instância pronta para executar. Devolve o código de saída, que não é 0 se ele tem erros. */
int carregar_programa(Enlace *en, const char *arquivo, int biblioteca, FILE *entrada, Node **principal) {
    /* o próprio programa entra no registro antes de ser lido: um módulo que o importe forma um círculo */
    en->carregando = 1;
    char *caminho = xstrdup(en, arquivo);
    normalizar_caminho(caminho);
    int negado = 0, formata = en->modo == FORMATAR || en->modo == CONFERIR_FORMATO;
    const Aberto *aberto = achar_aberto(en, caminho, NULL);
    char *real = (aberto && !aberto->real) || formata ? NULL : identificar_arquivo(en, arquivo, 0, &negado);
    if (!aberto) aberto = achar_aberto(en, NULL, real);
    en->arquivo_atual = registrar_arquivo(en, caminho, real);
    const char *pasta = strrchr(caminho, '/');
    en->arquivos[0].relativo = xstrdup(en, pasta ? pasta + 1 : caminho);
    pilha_importacao_push(en, en->arquivo_atual);
    if (formata) encerrar(en, formatar_arquivo(en, arquivo, entrada));
    char *fonte = ler_fonte(en, aberto, aberto ? NULL : abrir_arquivo(en, arquivo, "rb"), arquivo, (Lugar){0});   /* escolhido por quem executa */
    conferir_utf8(en, fonte);
    Tokens toks = lexar(en, fonte, 1, 0, 0);
    Node *programa = parse(en, toks);
    acusar_ciclos(en);
    en->ha_erro_de_escrita = en->n_diagnosticos > 0;
    if (en->ha_erro_de_escrita && en->modo != ANALISAR) terminar_leitura(en);   /* o editor quer os nomes assim mesmo */
    en->n_pilha_importacao--;

    en->globais = env_new(en, NULL);
    en->estado_aleatorio = (uint64_t)builtin_agora_ms(en, NULL, 0).ival ^ (uint64_t)(uintptr_t)en;
    for (const BuiltinDef *b = BUILTINS; b->nome; b++) {
        Value f = {0}; f.tipo = V_BUILTIN; f.builtin = b->fn;
        env_definir(en, en->globais, b->nome, f);
    }

    separar_embutidas(en, programa);

    *principal = NULL;
    for (int i = 0; i < programa->list_len; i++) {
        Node *d = programa->list[i];
        passo(en, NULL);   /* env_definir procura entre os que já existem */
        if (d->tipo == ND_FUNC_DECL && d->dono) {
            CRESCER(en->metodos_decls, en->n_metodos_decls, en->cap_metodos_decls);
            en->metodos_decls[en->n_metodos_decls++] = d;
        } else if (d->tipo == ND_FUNC_DECL) {
            Value f = {0}; f.tipo = V_FUNC; f.func_decl = d; f.closure = en->globais; env_retain(en->globais);
            env_definir(en, en->globais, d->str, f);
            if (strcmp(d->str, "principal") == 0) *principal = d;
        } else if (d->tipo == ND_TIPO_DECL || d->tipo == ND_INTERFACE_DECL) {
            CRESCER(en->decls_tipos, en->n_decls_tipos, en->cap_decls_tipos);
            en->decls_tipos[en->n_decls_tipos++] = d;
        }
    }
    if (!*principal && !biblioteca && !en->ha_erro_de_escrita) {
        char falta[600];
        Sugestao s = procurar_parecido("principal");
        for (int i = 0; i < programa->list_len; i++) if (programa->list[i]->tipo == ND_FUNC_DECL && !programa->list[i]->arquivo && !programa->list[i]->dono) considerar(en, &s, programa->list[i]->str);
        int modulo = 0;   /* tem o que ser importado? */
        for (int i = 0; i < programa->list_len; i++) modulo |= !programa->list[i]->arquivo;
        if (s.achado) snprintf(falta, sizeof falta, "função 'principal' não encontrada: é por ela que o programa começa. A função '%.200s' devia ter esse nome?", s.achado);
        else snprintf(falta, sizeof falta, "função 'principal' não encontrada: %s", modulo ?
                      "este arquivo é um módulo, para ser usado com 'importar'. Execute o programa que o importa ou, se o programa é este, escreva 'func principal():'" :
                      "é por ela que o programa começa. Escreva 'func principal():' e, abaixo, as instruções");
        if (en->modo == EXECUTAR) erro_fatal(en, "%s", falta);
        diagnosticar(en, "E6005", (Lugar){1, 0, 0}, falta);
    }

    checar_programa(en, programa);
    if (en->modo != EXECUTAR) terminar_verificacao(en);
    if (en->n_diagnosticos > 0) {
        ordenar_por_arquivo(en);
        escrever_erros(en, "%d erro(s) de tipo -- o programa não foi executado:\n", en->n_diagnosticos);
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            char buf[2048];
            escrever_lugar(en, buf, sizeof buf, d->arquivo, d->onde.linha, d->mensagem);
            escrever_erros(en, "  %s\n", buf);
        }
        return 1;
    }

    en->carregando = 0;
    return 0;
}

/* NULL se faltar memória. Sem 'erros', a saída e os erros ficam na instância. */
Enlace *enlace_abrir(Modo modo, const LimitesDeUso *uso, FILE *saida, FILE *erros) {
    Enlace *en = calloc(1, sizeof *en);
    if (!en) return NULL;
    if (!erros) {
        en->cap_erros = 512;   /* cabe a mensagem de falta de memória */
        en->texto_erros = malloc(en->cap_erros);
        if (!en->texto_erros) { free(en); return NULL; }
        en->texto_erros[0] = 0;
    }
    en->modo = modo; en->saida = saida; en->erros = erros;
    en->blocos.ant = en->blocos.prox = &en->blocos;
    aplicar_limites_de_uso(en, uso);
    return en;
}
/* devolve tudo que a instância ainda tem */
void enlace_fechar(Enlace *en) {
    if (en->arquivo_aberto) fclose(en->arquivo_aberto);
    for (Bloco *b = en->blocos.prox; b != &en->blocos; ) {
        Bloco *prox = b->prox;
        free((char *)b - en->antes_do_bloco);
        b = prox;
    }
    free(en->texto_erros);
    free(en);
}

/* Roda 'principal' ou, na biblioteca, 'fazer', em uma tarefa. O escalonador só existe durante a execução: a próxima pode vir de
   outra thread. */
static void executar_tarefas(Enlace *en, Node *principal, void (*fazer)(Enlace *, void *), void *dado) {
    escalonador_preparar(en);
    en->escalonador_pronto = 1;
    escalonador_rodar(en, tarefa_criar_principal(en, principal, fazer, dado));
}
static void terminar_execucao(Enlace *en) {
    en->tarefa_atual = NULL;
    abandonar_tarefas(en);
    if (en->escalonador_pronto) escalonador_desfazer(en);
    en->escalonador_pronto = 0;
}
/* Uma chamada da biblioteca. Devolve o código de saída; depois de um erro que o programa podia capturar, a instância continua. */
int enlace_executar(Enlace *en, void (*fazer)(Enlace *, void *), void *dado) {
    limpar_textos(en);
    en->codigo = 0;
    contar_tempo(en, 1);
    if (setjmp(en->fim) == 0) executar_tarefas(en, NULL, fazer, dado);
    else en->encerrando = 1;
    contar_tempo(en, 0);
    terminar_execucao(en);
    return en->codigo;
}

/* Executa ou confere um arquivo numa instância nova e devolve o código de saída. Erros vão para
   'erros'; nenhum encerra o processo. 'uso': os limites e as permissões, ou NULL. 'biblioteca': o arquivo é um módulo, sem 'principal'. 'abertos': os
   arquivos abertos em um editor (ver ler_abertos), ou NULL; ao formatar, o próprio programa. */
int enlace_rodar(const char *arquivo, Modo modo, int biblioteca, const LimitesDeUso *uso, FILE *abertos, FILE *saida, FILE *erros) {
    Enlace *en = enlace_abrir(modo, uso, saida, erros);
    if (!en) { fprintf(erros, "erro: sem memória\n"); return modo == EXECUTAR ? 1 : 2; }
    en->base_pilha_analise = AQUI_NA_PILHA;
    if (setjmp(en->fim) == 0) {
        if (abertos && modo == ANALISAR) ler_abertos(en, abertos);
        aplicar_permissoes(en, uso, arquivo);
        if (modo == DESCREVER) descrever_linguagem(en);
        else {
            Node *principal;
            en->codigo = carregar_programa(en, arquivo, biblioteca, abertos, &principal);
            if (!en->codigo) executar_tarefas(en, principal, NULL, NULL);
        }
    }
    int codigo = en->codigo;
    terminar_execucao(en);
    enlace_fechar(en);
    return codigo;
}
