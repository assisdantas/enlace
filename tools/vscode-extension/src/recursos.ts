// Erros, sugestões, navegação e formatação no VS Code, com o que `analise.ts` obtém do interpretador.
import { readFile } from 'node:fs/promises';
import * as vscode from 'vscode';
import * as nucleo from './analise.js';
import type { Situacao } from './interpretador.js';

const PAUSA = 200; // ms sem digitar antes de analisar
const SELETOR: vscode.DocumentSelector = { language: 'enlace', scheme: 'file' };

interface Resultado { versao: number; analise: nucleo.Analise; uris: vscode.Uri[]; textos: (string[] | undefined)[] }
interface EmCurso { versao: number; cancelar: AbortController; promessa: Promise<Resultado | undefined> }

const resultados = new Map<string, Resultado>();
const emCurso = new Map<string, EmCurso>();
const esperas = new Map<string, NodeJS.Timeout>();
let problemas: vscode.DiagnosticCollection;
let obterSituacao: () => Promise<Situacao>;
let linguagem: { caminho: string; dados: Promise<nucleo.Linguagem> } | undefined;
let jaAvisou = false;

export function ativarRecursos(contexto: vscode.ExtensionContext, situacao: () => Promise<Situacao>): void {
  obterSituacao = situacao;
  problemas = vscode.languages.createDiagnosticCollection('enlace');
  const vigia = vscode.workspace.createFileSystemWatcher('**/*.enlace');
  contexto.subscriptions.push(
    problemas, vigia,
    vigia.onDidChange(agendarTodos), vigia.onDidCreate(agendarTodos), vigia.onDidDelete(agendarTodos),
    vscode.workspace.onDidOpenTextDocument(agendar),
    vscode.workspace.onDidChangeTextDocument((e) => {
      if (!serve(e.document) || !e.contentChanges.length) return;
      agendar(e.document);
      // quem importa este arquivo também muda de resultado
      const chave = e.document.uri.toString();
      for (const outro of abertos()) if (resultados.get(outro.uri.toString())?.uris.slice(1).some((u) => u.toString() === chave)) agendar(outro);
    }),
    vscode.workspace.onDidCloseTextDocument((d) => esquecer(d.uri.toString())),
    vscode.languages.registerCompletionItemProvider(SELETOR, { provideCompletionItems: sugerir }, '.'),
    vscode.languages.registerHoverProvider(SELETOR, { provideHover: explicar }),
    vscode.languages.registerDefinitionProvider(SELETOR, { provideDefinition: definir }),
    vscode.languages.registerReferenceProvider(SELETOR, { provideReferences: referencias }),
    vscode.languages.registerDocumentSymbolProvider(SELETOR, { provideDocumentSymbols: estrutura }),
    vscode.languages.registerDocumentFormattingEditProvider({ language: 'enlace' }, { provideDocumentFormattingEdits: formatar }),
    { dispose: () => { for (const chave of [...esperas.keys(), ...emCurso.keys()]) esquecer(chave); } },
  );
  agendarTodos();
}

/** Outro interpretador, ou pasta que passou a ser confiável: tudo o que se sabia deixa de valer. */
export function recomecar(): void {
  linguagem = undefined;
  jaAvisou = false;
  for (const chave of new Set([...resultados.keys(), ...emCurso.keys()])) esquecer(chave);
  agendarTodos();
}

const serve = (d: vscode.TextDocument): boolean => d.languageId === 'enlace' && d.uri.scheme === 'file' && !d.isClosed;
const abertos = (): vscode.TextDocument[] => vscode.workspace.textDocuments.filter(serve);

function agendarTodos(): void { abertos().forEach(agendar); }
function agendar(d: vscode.TextDocument): void {
  if (!serve(d)) return;
  const chave = d.uri.toString();
  clearTimeout(esperas.get(chave));
  esperas.set(chave, setTimeout(() => { esperas.delete(chave); void analisar(d); }, PAUSA));
}
function esquecer(chave: string): void {
  clearTimeout(esperas.get(chave));
  esperas.delete(chave);
  emCurso.get(chave)?.cancelar.abort();
  emCurso.delete(chave);
  if (resultados.delete(chave)) publicar();
}

/** Caminho do interpretador, se ele puder analisar. Em pasta não confiável, nada é chamado. */
async function interpretador(): Promise<string | undefined> {
  if (!vscode.workspace.isTrusted) return undefined;
  const s = await obterSituacao();
  return (s.tipo === 'testado' || s.tipo === 'nao_testado') && nucleo.sabeAnalisar(s.versao) ? s.caminho : undefined;
}

function analisar(d: vscode.TextDocument): Promise<Resultado | undefined> {
  const chave = d.uri.toString();
  emCurso.get(chave)?.cancelar.abort();
  const esta: EmCurso = { versao: d.version, cancelar: new AbortController(), promessa: Promise.resolve(undefined) };
  emCurso.set(chave, esta);
  esta.promessa = (async () => {
    try {
      const caminho = await interpretador();
      if (!caminho || esta.cancelar.signal.aborted) return undefined;
      const versao = (esta.versao = d.version);
      const textos = new Map(abertos().map((a) => [a.uri.toString(), a.getText()]));
      const analise = await nucleo.analisar(caminho, d.uri.fsPath, abertos().map((a) => ({ caminho: a.uri.fsPath, texto: a.getText() })), esta.cancelar.signal);
      const uris = analise.arquivos.map((a) => vscode.Uri.file(a));
      const linhas = await Promise.all(uris.map(async (u) => {
        const texto = textos.get(u.toString()) ?? await readFile(u.fsPath, 'utf8').catch(() => undefined);
        return texto?.replace(/^\uFEFF/, '').split(/\r?\n/);
      }));
      if (esta.cancelar.signal.aborted) return undefined;
      const resultado = { versao, analise, uris, textos: linhas };
      resultados.set(chave, resultado);
      publicar();
      return resultado;
    } catch (erro) {
      if (!esta.cancelar.signal.aborted && !jaAvisou) {
        jaAvisou = true;
        void vscode.window.showWarningMessage(`Enlace: não foi possível analisar o programa: ${erro instanceof Error ? erro.message : String(erro)}.`);
      }
      return undefined;
    } finally {
      if (emCurso.get(chave) === esta) emCurso.delete(chave);
    }
  })();
  return esta.promessa;
}

/** A análise do texto atual. Se ela falhar ou for trocada por outra, a última que deu certo. */
async function atual(d: vscode.TextDocument): Promise<Resultado | undefined> {
  const chave = d.uri.toString(), pronto = resultados.get(chave), correndo = emCurso.get(chave);
  if (!correndo && !esperas.has(chave) && pronto?.versao === d.version) return pronto;
  if (correndo?.versao === d.version && !esperas.has(chave)) return (await correndo.promessa) ?? resultados.get(chave);
  clearTimeout(esperas.get(chave));
  esperas.delete(chave);
  return (await analisar(d)) ?? resultados.get(chave);
}

/** Um erro de módulo aparece no módulo. Se ele está aberto, vale a análise dele, que é a mais recente. */
function publicar(): void {
  const porArquivo = new Map<string, { uri: vscode.Uri; itens: Map<string, vscode.Diagnostic> }>();
  for (const [raiz, r] of resultados) {
    for (const d of r.analise.diagnosticos) {
      const uri = r.uris[d.arquivo], chave = uri.toString();
      if (chave !== raiz && resultados.has(chave)) continue;
      const item = new vscode.Diagnostic(trecho(r, d), d.mensagem, d.severidade === 'erro' ? vscode.DiagnosticSeverity.Error : vscode.DiagnosticSeverity.Warning);
      item.source = 'Enlace';
      item.code = d.codigo;
      const lugar = porArquivo.get(chave) ?? { uri, itens: new Map() };
      lugar.itens.set(`${d.codigo} ${d.inicio} ${d.mensagem}`, item);
      porArquivo.set(chave, lugar);
    }
  }
  problemas.clear();
  problemas.set([...porArquivo.values()].map(({ uri, itens }) => [uri, [...itens.values()]]));
}

function trecho(r: Resultado, t: nucleo.Trecho): vscode.Range {
  const coluna = ([linha, bytes]: nucleo.Posicao) => new vscode.Position(linha - 1, nucleo.colunaDoEditor(r.textos[t.arquivo]?.[linha - 1] ?? ' '.repeat(bytes), bytes));
  return new vscode.Range(coluna(t.inicio), coluna(t.fim));
}
const lugar = (r: Resultado, t: nucleo.Trecho): vscode.Location => new vscode.Location(r.uris[t.arquivo], trecho(r, t));
const posicaoDoNucleo = (d: vscode.TextDocument, p: vscode.Position): nucleo.Posicao => [p.line + 1, nucleo.colunaDoNucleo(d.lineAt(p.line).text, p.character)];

async function descricao(): Promise<nucleo.Linguagem | undefined> {
  const caminho = await interpretador();
  if (!caminho) return undefined;
  if (linguagem?.caminho !== caminho) linguagem = { caminho, dados: nucleo.descreverLinguagem(caminho) };
  return linguagem.dados.catch(() => { linguagem = undefined; return undefined; });
}

const TIPOS_DE_ITEM: Record<nucleo.Simbolo['classe'], vscode.CompletionItemKind> = {
  funcao: vscode.CompletionItemKind.Function, metodo: vscode.CompletionItemKind.Method, tipo: vscode.CompletionItemKind.Struct, interface: vscode.CompletionItemKind.Interface,
  campo: vscode.CompletionItemKind.Field, parametro: vscode.CompletionItemKind.Variable, variavel: vscode.CompletionItemKind.Variable,
  modulo: vscode.CompletionItemKind.Module,
};
const NOME = '[\\p{L}_][\\p{L}\\p{N}_]*';
const DEPOIS_DE_PONTO = new RegExp(`(?:^|[^\\p{L}\\p{N}_.)\\]])((?:${NOME}\\.)+)(?:${NOME})?$`, 'u');
const NOME_NOVO = new RegExp(`(?:^|\\s)(?:var|func|funcao|função|tipo|interface|fixo|como|cada)\\s+(?:${NOME})?$`, 'u');

async function sugerir(d: vscode.TextDocument, p: vscode.Position): Promise<vscode.CompletionItem[]> {
  const linha = d.lineAt(p.line).text.slice(0, p.character);
  if (!nucleo.emCodigo(linha) || NOME_NOVO.test(linha)) return [];
  const membro = new RegExp(`\\.(?:${NOME})?$`, 'u').test(linha);
  const caminho = DEPOIS_DE_PONTO.exec(linha)?.[1].split('.').slice(0, -1);
  if (membro && !caminho) return [];
  const [r, l] = await Promise.all([atual(d), membro ? undefined : descricao()]);
  const posicao = posicaoDoNucleo(d, p);
  const simbolos = !r ? [] : caminho ? nucleo.membrosDe(r.analise, caminho, posicao) : nucleo.visiveisEm(r.analise, posicao);
  const itens = simbolos.map((s) => item(s.nome, TIPOS_DE_ITEM[s.classe], '1', nucleo.assinatura(r!.analise, s)));
  const usados = new Set(simbolos.map((s) => s.nome));
  const acrescentar = (nomes: string[], tipo: vscode.CompletionItemKind, ordem: string) =>
    itens.push(...nomes.filter((n) => !usados.has(n)).map((n) => item(n, tipo, ordem)));
  if (l) {
    for (const f of l.funcoes) if (!usados.has(f.nome)) itens.push(item(f.nome, vscode.CompletionItemKind.Function, '2', nucleo.assinaturaEmbutida(f)));
    acrescentar(l.construtores, vscode.CompletionItemKind.Constructor, '3');
    // `decimal` é tipo e também função embutida
    acrescentar(l.tipos.filter((t) => !l.funcoes.some((f) => f.nome === t)), vscode.CompletionItemKind.Class, '3');
    acrescentar(l.palavras, vscode.CompletionItemKind.Keyword, '4');
  }
  return itens;
}
function item(nome: string, tipo: vscode.CompletionItemKind, ordem: string, detalhe?: string): vscode.CompletionItem {
  const i = new vscode.CompletionItem(nome, tipo);
  i.sortText = ordem + nome;
  i.detail = detalhe;
  return i;
}

async function achar(d: vscode.TextDocument, p: vscode.Position): Promise<{ r: Resultado; s: nucleo.Simbolo } | undefined> {
  const r = await atual(d);
  const s = r && r.versao === d.version ? nucleo.simboloEm(r.analise, posicaoDoNucleo(d, p)) : undefined;
  return r && s ? { r, s } : undefined;
}

async function explicar(d: vscode.TextDocument, p: vscode.Position): Promise<vscode.Hover | undefined> {
  const achado = await achar(d, p);
  let texto = achado && nucleo.assinatura(achado.r.analise, achado.s);
  if (!texto) {
    const palavra = d.getWordRangeAtPosition(p);
    const antes = palavra && d.lineAt(p.line).text.slice(0, palavra.start.character);
    if (!palavra || antes!.endsWith('.') || !nucleo.emCodigo(antes!)) return undefined;
    const embutida = (await descricao())?.funcoes.find((f) => f.nome === d.getText(palavra));
    // `decimal` também é tipo: só é função quando chamada
    if (!embutida || !/^\s*\(/.test(d.lineAt(p.line).text.slice(palavra.end.character))) return undefined;
    texto = nucleo.assinaturaEmbutida(embutida);
  }
  return new vscode.Hover(new vscode.MarkdownString().appendCodeblock(texto, 'enlace'));
}

async function definir(d: vscode.TextDocument, p: vscode.Position): Promise<vscode.Location | undefined> {
  const achado = await achar(d, p);
  if (!achado) return undefined;
  const { r, s } = achado;
  return s.modulo === undefined ? lugar(r, s) : new vscode.Location(r.uris[s.modulo], new vscode.Position(0, 0));
}

/** Procura em todos os arquivos abertos e nos que eles importam. */
async function referencias(d: vscode.TextDocument, p: vscode.Position, contexto: vscode.ReferenceContext): Promise<vscode.Location[]> {
  const achado = await achar(d, p);
  if (!achado) return [];
  const arquivo = achado.r.uris[achado.s.arquivo].toString(), inicio = String(achado.s.inicio);
  const lugares = new Map<string, vscode.Location>();
  const juntar = (l: vscode.Location) => lugares.set(`${l.uri} ${l.range.start.line} ${l.range.start.character}`, l);
  for (const r of (await Promise.all(abertos().map(atual)))) {
    const s = r?.analise.simbolos.find((x) => String(x.inicio) === inicio && r.uris[x.arquivo].toString() === arquivo);
    if (!r || !s) continue;
    if (contexto.includeDeclaration) juntar(lugar(r, s));
    for (const o of r.analise.ocorrencias) if (o.simbolo === s.id) juntar(lugar(r, o));
  }
  return [...lugares.values()];
}

async function estrutura(d: vscode.TextDocument): Promise<vscode.DocumentSymbol[]> {
  const r = await atual(d);
  if (!r || r.versao !== d.version) return [];
  const do_arquivo = r.analise.simbolos.filter((s) => s.arquivo === 0);
  const criar = (s: nucleo.Simbolo, tipo: vscode.SymbolKind, bloco: boolean): vscode.DocumentSymbol => {
    const nome = trecho(r, s);
    let fim = nome.start.line;
    // função e tipo ficam sempre na margem: o bloco vai até a próxima linha que volta a ela
    if (bloco) for (let i = fim + 1; i < d.lineCount && !/^[^\s)\]]/.test(d.lineAt(i).text); i++) if (d.lineAt(i).text.trim()) fim = i;
    return new vscode.DocumentSymbol(s.nome, s.tipo ?? '', tipo, bloco ? new vscode.Range(nome.start.line, 0, fim, d.lineAt(fim).text.length) : nome, nome);
  };
  const interfaces = new Set(do_arquivo.filter((s) => s.classe === 'interface').map((s) => s.id));
  return do_arquivo.filter((s) => s.classe === 'funcao' || (s.classe === 'metodo' && !interfaces.has(s.dono!)) || s.classe === 'tipo' || s.classe === 'interface').map((s) => {
    const simbolo = criar(s, s.classe === 'tipo' ? vscode.SymbolKind.Struct : s.classe === 'interface' ? vscode.SymbolKind.Interface : s.classe === 'metodo' ? vscode.SymbolKind.Method : vscode.SymbolKind.Function, true);
    if (s.classe === 'tipo') simbolo.children = do_arquivo.filter((c) => c.classe === 'campo' && c.dono === s.id).map((c) => criar(c, vscode.SymbolKind.Field, false));
    if (s.classe === 'interface') simbolo.children = do_arquivo.filter((c) => c.classe === 'metodo' && c.dono === s.id).map((c) => criar(c, vscode.SymbolKind.Method, false));
    return simbolo;
  });
}

async function formatar(d: vscode.TextDocument): Promise<vscode.TextEdit[]> {
  const caminho = await interpretador();
  const dizer = (texto: string) => { vscode.window.setStatusBarMessage(`Enlace: ${texto}`, 8000); return []; };
  if (!caminho) return dizer('para formatar, é preciso o interpretador 0.8 ou mais novo, em uma pasta confiável');
  try {
    const texto = d.getText(), novo = await nucleo.formatar(caminho, texto);
    if (novo === undefined) return dizer('não formatado, porque o programa tem erro de escrita');
    return novo === texto ? [] : [vscode.TextEdit.replace(new vscode.Range(new vscode.Position(0, 0), d.lineAt(d.lineCount - 1).range.end), novo)];
  } catch (erro) {
    return dizer(`não foi possível formatar: ${erro instanceof Error ? erro.message : String(erro)}`);
  }
}
