// Conversa com `enlace --analisar`, `--formatar` e `--descrever-linguagem`, e escolhe o que mostrar em cada posição.
// Só seleciona o que o interpretador informou: tipos e nomes nunca são deduzidos aqui. Sem dependência do VS Code.
// O contrato está em projeto/ferramentas/ARCHITECTURE.md.
import { spawn } from 'node:child_process';
import * as path from 'node:path';

/** Linha a partir de 1 e coluna em bytes UTF-8 a partir de 0, como o interpretador informa. */
export type Posicao = [linha: number, coluna: number];
export interface Trecho { arquivo: number; inicio: Posicao; fim: Posicao }
export interface Diagnostico extends Trecho { codigo: string; severidade: string; linha: number; mensagem: string }
export interface Simbolo extends Trecho {
  id: number;
  classe: 'funcao' | 'metodo' | 'tipo' | 'interface' | 'campo' | 'parametro' | 'variavel' | 'modulo';
  nome: string; tipo?: string; simboloDoTipo?: number; dono?: number; ate?: number; modulo?: number;
  privado?: true; opcional?: true; variadico?: true; fixo?: true;
}
export interface Analise { formato: number; arquivos: string[]; diagnosticos: Diagnostico[]; simbolos: Simbolo[]; ocorrencias: (Trecho & { simbolo: number })[] }
export interface FuncaoEmbutida { nome: string; parametros?: string[]; tipo?: string; livre?: true; opcionais?: number }
export interface Linguagem { formato: number; palavras: string[]; tipos: string[]; construtores: string[]; funcoes: FuncaoEmbutida[] }
export interface Aberto { caminho: string; texto: string }

const FORMATO = 1;
const TEMPO_LIMITE = 10_000;
const SAIDA_LIMITE = 64 * 1024 * 1024;

/** `--analisar` e `--formatar` existem desde a 0.8. Chamar uma versão anterior com essas opções não teria sentido. */
export function sabeAnalisar(versao: string): boolean {
  const [maior, menor] = versao.split('.').map(Number);
  return maior > 0 || menor >= 8;
}

/** Programa e lista de argumentos, sem shell. Rejeita se o processo não terminar por conta própria. */
function chamar(caminho: string, argumentos: string[], entrada: string, sinal?: AbortSignal): Promise<{ codigo: number; saida: string }> {
  return new Promise((resolver, rejeitar) => {
    const processo = spawn(caminho, argumentos, { cwd: path.dirname(caminho), windowsHide: true, timeout: TEMPO_LIMITE, signal: sinal, stdio: ['pipe', 'pipe', 'ignore'] });
    const partes: Buffer[] = [];
    let tamanho = 0;
    processo.stdout.on('data', (parte: Buffer) => {
      partes.push(parte);
      if ((tamanho += parte.length) > SAIDA_LIMITE) processo.kill();
    });
    processo.on('error', rejeitar);
    processo.on('close', (codigo) => {
      if (codigo === null) rejeitar(new Error('o interpretador foi interrompido'));
      else resolver({ codigo, saida: Buffer.concat(partes).toString('utf8') });
    });
    processo.stdin.on('error', () => {}); // o processo terminou sem ler tudo; o código de saída conta o que houve
    processo.stdin.end(entrada);
  });
}

function ler<T extends { formato: number }>(saida: string): T {
  const documento = JSON.parse(saida) as T;
  if (documento.formato !== FORMATO) throw new Error('o interpretador é mais novo do que esta extensão; atualize a extensão');
  return documento;
}

/** Analisa sem executar. `abertos` vale no lugar do que está no disco e inclui o próprio arquivo. */
export async function analisar(caminho: string, arquivo: string, abertos: Aberto[], sinal?: AbortSignal): Promise<Analise> {
  const entrada = abertos.map((a) => `${Buffer.byteLength(a.texto)} ${a.caminho}\n${a.texto}\n`).join('');
  // --biblioteca: a falta de 'principal' não é erro em um módulo, e só quem executa sabe se o arquivo é um
  const { codigo, saida } = await chamar(caminho, ['--analisar', '--biblioteca', '--abertos', arquivo], entrada, sinal);
  if (codigo > 1) throw new Error(`a análise terminou com código ${codigo}`);
  return ler<Analise>(saida);
}

/** Devolve undefined se o programa tem erro de escrita: aí nada deve mudar. */
export async function formatar(caminho: string, texto: string, sinal?: AbortSignal): Promise<string | undefined> {
  const { codigo, saida } = await chamar(caminho, ['--formatar', '--entrada'], texto, sinal);
  if (codigo > 1) throw new Error(`a formatação terminou com código ${codigo}`);
  return codigo === 0 ? saida : undefined;
}

export async function descreverLinguagem(caminho: string): Promise<Linguagem> {
  return ler<Linguagem>((await chamar(caminho, ['--descrever-linguagem'], '')).saida);
}

/** Coluna em bytes UTF-8 para coluna em UTF-16, a do editor. */
export function colunaDoEditor(linha: string, bytes: number): number {
  let coluna = 0;
  for (const letra of linha) {
    if (bytes <= 0) break;
    bytes -= Buffer.byteLength(letra);
    coluna += letra.length;
  }
  return coluna;
}
export const colunaDoNucleo = (linha: string, coluna: number): number => Buffer.byteLength(linha.slice(0, coluna));

const contem = (t: Trecho, arquivo: number, [linha, coluna]: Posicao): boolean =>
  t.arquivo === arquivo && t.inicio[0] === linha && t.inicio[1] <= coluna && coluna <= t.fim[1];

/** O nome declarado ou usado na posição. O arquivo analisado é sempre o 0. */
export function simboloEm(a: Analise, posicao: Posicao): Simbolo | undefined {
  const uso = a.ocorrencias.find((o) => contem(o, 0, posicao));
  return uso ? a.simbolos.find((s) => s.id === uso.simbolo) : a.simbolos.find((s) => contem(s, 0, posicao));
}

const antes = (s: Simbolo, [linha, coluna]: Posicao): boolean => s.inicio[0] < linha || (s.inicio[0] === linha && s.fim[1] < coluna);

/** O que pode ser escrito na posição, sem ponto antes. Um nome de dentro esconde o de fora. */
export function visiveisEm(a: Analise, posicao: Posicao): Simbolo[] {
  const nomes = new Map<string, Simbolo>();
  for (const s of a.simbolos) {
    if (s.arquivo !== 0 || s.classe === 'campo' || s.classe === 'metodo') continue;
    if (s.ate !== undefined && !(antes(s, posicao) && posicao[0] < s.ate)) continue;
    const outro = nomes.get(s.nome);
    if (!outro || outro.ate === undefined || (s.ate !== undefined && antes(outro, s.inicio))) nomes.set(s.nome, s);
  }
  return [...nomes.values()];
}

/** O que pode vir depois de `a.b.`: campos e métodos do tipo, ou o conteúdo do módulo. */
export function membrosDe(a: Analise, caminho: string[], posicao: Posicao): Simbolo[] {
  let opcoes = visiveisEm(a, posicao);
  for (const nome of caminho) {
    const s = opcoes.find((o) => o.nome === nome);
    if (s?.classe === 'modulo') {
      opcoes = s.modulo === undefined ? [] : a.simbolos.filter((m) => m.arquivo === s.modulo && !m.privado && (m.classe === 'funcao' || m.classe === 'tipo' || m.classe === 'interface'));
    } else if (s?.simboloDoTipo !== undefined && s.classe !== 'funcao' && s.classe !== 'metodo') {
      opcoes = a.simbolos.filter((m) => m.dono === s.simboloDoTipo && (m.classe === 'campo' || m.classe === 'metodo') && (!m.privado || m.arquivo === 0));
    } else return [];
  }
  return opcoes;
}

/** Onde está o cursor: nada de sugestões dentro de um texto ou de um comentário, salvo entre `{` e `}`. */
export function emCodigo(antesDoCursor: string): boolean {
  const pilha: ('texto' | 'chave')[] = [];
  for (let i = 0; i < antesDoCursor.length; i++) {
    const letra = antesDoCursor[i];
    if (pilha.at(-1) === 'texto') {
      if (letra === '\\') i++;
      else if (letra === '"') pilha.pop();
      else if (letra === '{') pilha.push('chave');
    } else if (letra === '"') pilha.push('texto');
    else if (letra === '}' && pilha.length) pilha.pop();
    else if (letra === '/' && antesDoCursor[i + 1] === '/' && !pilha.length) return false;
  }
  return pilha.at(-1) !== 'texto';
}

/** `func saudar(self: Cliente, vezes: inteiro) -> texto em Cliente`, com o que o interpretador informou. */
export function assinatura(a: Analise, s: Simbolo): string {
  const tipado = (nome: string, tipo?: string) => (tipo ? `${nome}: ${tipo}` : nome);
  const dono = a.simbolos.find((d) => d.id === s.dono);
  const parte = (p: Simbolo) => `${p.variadico ? '...' : ''}${tipado(p.nome, p.tipo)}${p.opcional ? ' (opcional)' : ''}`;
  const partes = (classe: string) => a.simbolos.filter((p) => p.dono === s.id && p.classe === classe).map(parte).join(', ');
  switch (s.classe) {
    case 'funcao': case 'metodo':
      return `func ${s.nome}(${partes('parametro')})${s.tipo ? ` -> ${s.tipo}` : ''}${s.classe === 'metodo' && dono ? ` em ${dono.nome}` : ''}`;
    case 'tipo': return `tipo ${s.nome}(${partes('campo')})`;
    case 'interface': return `interface ${s.nome}`;
    case 'modulo': return `módulo ${s.nome}`;
    case 'variavel': return `${s.fixo ? 'fixo' : 'var'} ${tipado(s.nome, s.tipo)}`;
    case 'campo': return `campo ${dono ? `${dono.nome}.` : ''}${parte(s)}`;
    case 'parametro': return `parâmetro ${parte(s)}`;
  }
}

export const assinaturaEmbutida = (f: FuncaoEmbutida): string => `func ${f.nome}(${f.livre ? '...' : (f.parametros ?? []).map((p, i, todos) => (i < todos.length - (f.opcionais ?? 0) ? p : `[${p}]`)).join(', ')})${f.tipo ? ` -> ${f.tipo}` : ''}`;
