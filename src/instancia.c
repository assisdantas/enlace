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

/* do arquivo ao código de saída */
static int rodar(Enlace *en, const char *arquivo, int biblioteca, FILE *entrada) {
    /* registra o arquivo raiz na pilha/cache de importação ANTES de parseá-lo, senão um
       'importar' que forma ciclo de volta pro próprio arquivo raiz não seria detectado
       (só arquivos que passaram por mesclar_importado ficavam na pilha) */
    pilha_importacao_push(en, arquivo);
    normalizar_caminho(en->pilha_importacao[0]);
    en->arquivo_atual = registrar_arquivo(en, en->pilha_importacao[0]);
    if (en->modo == FORMATAR || en->modo == CONFERIR_FORMATO) return formatar_arquivo(en, arquivo, entrada);
    char *fonte = ler_arquivo(en, achar_aberto(en, en->pilha_importacao[0]) ? en->pilha_importacao[0] : arquivo, (Lugar){0});
    conferir_utf8(en, fonte);
    Tokens toks = lexar(en, fonte, 1, 0, 0);
    Node *programa = parse(en, toks);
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

    Node *principal = NULL;
    for (int i = 0; i < programa->list_len; i++) {
        Node *d = programa->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) {
            CRESCER(en->metodos_decls, en->n_metodos_decls, en->cap_metodos_decls);
            en->metodos_decls[en->n_metodos_decls++] = d;
        } else if (d->tipo == ND_FUNC_DECL) {
            Value f = {0}; f.tipo = V_FUNC; f.func_decl = d; f.closure = en->globais; env_retain(en->globais);
            env_definir(en, en->globais, d->str, f);
            if (strcmp(d->str, "principal") == 0) principal = d;
        } else if (d->tipo == ND_TIPO_DECL || d->tipo == ND_INTERFACE_DECL) {
            CRESCER(en->decls_tipos, en->n_decls_tipos, en->cap_decls_tipos);
            en->decls_tipos[en->n_decls_tipos++] = d;
        }
    }
    if (!principal && !biblioteca && !en->ha_erro_de_escrita) {
        const char *falta = "função 'principal' não encontrada";
        if (en->modo == EXECUTAR) erro_fatal(en, "%s", falta);
        diagnosticar(en, "E6005", (Lugar){1, 0, 0}, falta);
    }

    checar_programa(en, programa);
    if (en->modo != EXECUTAR) terminar_verificacao(en);
    if (en->n_diagnosticos > 0) {
        fprintf(en->erros, "%d erro(s) de tipo -- o programa não foi executado:\n", en->n_diagnosticos);
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            char buf[2048];
            escrever_lugar(en, buf, sizeof buf, d->arquivo, d->onde.linha, d->mensagem);
            fprintf(en->erros, "  %s\n", buf);
        }
        return 1;
    }

    escalonador_preparar(en);
    en->escalonador_pronto = 1;
    escalonador_rodar(en, tarefa_criar_principal(en, principal));
    return en->codigo;
}

/* devolve tudo que a instância ainda tem */
static void fechar(Enlace *en) {
    for (Tarefa *t = en->tarefas; t; ) {
        Tarefa *seguinte = t->seguinte;
        contexto_liberar(en, t);
        t = seguinte;
    }
    if (en->escalonador_pronto) escalonador_desfazer(en);
    if (en->arquivo_aberto) fclose(en->arquivo_aberto);
    for (Bloco *b = en->blocos.prox; b != &en->blocos; ) {
        Bloco *prox = b->prox;
        free((char *)b - en->antes_do_bloco);
        b = prox;
    }
    free(en);
}

/* Executa ou confere um arquivo numa instância nova e devolve o código de saída. Erros vão para
   'erros'; nenhum encerra o processo. 'uso': os limites e as permissões, ou NULL. 'biblioteca': o arquivo é um módulo, sem 'principal'. 'abertos': os
   arquivos abertos em um editor (ver ler_abertos), ou NULL; ao formatar, o próprio programa. */
int enlace_rodar(const char *arquivo, Modo modo, int biblioteca, const LimitesDeUso *uso, FILE *abertos, FILE *saida, FILE *erros) {
    Enlace *en = calloc(1, sizeof *en);
    if (!en) { fprintf(erros, "erro: sem memória\n"); return modo == EXECUTAR ? 1 : 2; }
    en->modo = modo; en->saida = saida; en->erros = erros;
    en->blocos.ant = en->blocos.prox = &en->blocos;
    aplicar_limites_de_uso(en, uso);
    en->base_pilha_analise = AQUI_NA_PILHA;
    if (setjmp(en->fim) == 0) {
        if (abertos && modo == ANALISAR) ler_abertos(en, abertos);
        aplicar_permissoes(en, uso, arquivo);
        if (modo == DESCREVER) descrever_linguagem(en);
        else en->codigo = rodar(en, arquivo, biblioteca, abertos);
    }
    int codigo = en->codigo;
    fechar(en);
    return codigo;
}
