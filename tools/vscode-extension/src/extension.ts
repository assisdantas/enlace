import { homedir } from 'node:os';
import * as path from 'node:path';
import * as vscode from 'vscode';
import { readFile } from 'node:fs/promises';
import { examinar, type Situacao, temVariavelDoEditor } from './interpretador.js';
import { programasQueUsam, temPrincipal } from './modulo.js';
import { ativarRecursos, recomecar } from './recursos.js';

const ORIGEM = 'Enlace';
const REABRIR = 'arquivoParaReabrir';

interface Execucao { tarefa?: vscode.TaskExecution; processo?: number; inicio: number; interrompida: boolean }
let atual: Execucao | undefined;
let estado: vscode.LanguageStatusItem;
let memoria: vscode.Memento;

export function activate(contexto: vscode.ExtensionContext): void {
  memoria = contexto.globalState;
  estado = vscode.languages.createLanguageStatusItem('enlace.interpretador', { language: 'enlace' });
  estado.name = 'Interpretador do Enlace';
  estado.command = { command: 'enlace.selecionarInterpretador', title: 'Selecionar' };
  contexto.subscriptions.push(
    estado,
    vscode.commands.registerCommand('enlace.executarArquivo', executarArquivo),
    vscode.commands.registerCommand('enlace.interromper', interromper),
    vscode.commands.registerCommand('enlace.selecionarInterpretador', selecionarInterpretador),
    vscode.workspace.onDidGrantWorkspaceTrust(() => trocarInterpretador()),
    vscode.workspace.onDidChangeConfiguration((e) => {
      if (e.affectsConfiguration('enlace.interpretador.caminho')) trocarInterpretador();
    }),
    vscode.tasks.onDidStartTaskProcess((e) => { if (atual && ehAtual(e.execution)) atual.processo = e.processId; }),
    vscode.tasks.onDidEndTaskProcess((e) => { if (ehAtual(e.execution)) encerrar(e.exitCode); }),
    // cobre o programa que nem chegou a iniciar, caso em que não há evento de processo
    vscode.tasks.onDidEndTask((e) => {
      const execucao = ehAtual(e.execution) ? atual : undefined;
      if (execucao) setTimeout(() => { if (atual === execucao) encerrar(undefined); }, 500);
    }),
  );
  void atualizarEstado();
  ativarRecursos(contexto, () => (conhecida ??= situacao()));
  void reabrirArquivo();
}

/** Um programa curto pode terminar antes de executeTask() devolver a execução; aí vale a origem da tarefa. */
function ehAtual(tarefa: vscode.TaskExecution): boolean {
  if (!atual) return false;
  return atual.tarefa ? atual.tarefa === tarefa : tarefa.task.source === ORIGEM;
}

/** Para analisar a cada pausa na digitação, a versão não é perguntada de novo; ao executar, sim. */
let conhecida: Promise<Situacao> | undefined;

function situacao(): Promise<Situacao> {
  return (conhecida = examinar(vscode.workspace.getConfiguration('enlace').get<string>('interpretador.caminho', '')));
}

function trocarInterpretador(): void {
  conhecida = undefined;
  void atualizarEstado();
  recomecar();
}

async function atualizarEstado(): Promise<void> {
  if (!vscode.workspace.isTrusted) {
    estado.text = 'Enlace: pasta não confiável';
    estado.detail = 'O interpretador só é usado em pastas confiáveis.';
    estado.severity = vscode.LanguageStatusSeverity.Information;
    return;
  }
  const s = await situacao();
  const achado = s.tipo === 'testado' || s.tipo === 'nao_testado';
  estado.text = achado ? `Enlace ${s.versao}` : 'Enlace: sem interpretador';
  estado.detail = s.mensagem;
  estado.severity = achado ? vscode.LanguageStatusSeverity.Information : vscode.LanguageStatusSeverity.Warning;
}

async function selecionarInterpretador(): Promise<void> {
  const escolha = await vscode.window.showQuickPick(
    [
      { label: 'Escolher arquivo...', arquivo: true },
      { label: 'Usar o que estiver no PATH', arquivo: false },
    ],
    { title: 'Interpretador do Enlace' },
  );
  if (!escolha) return;
  let caminho = '';
  if (escolha.arquivo) {
    const arquivos = await vscode.window.showOpenDialog({
      title: 'Selecione o interpretador do Enlace',
      openLabel: 'Selecionar',
      filters: process.platform === 'win32' ? { Programas: ['exe'] } : undefined,
    });
    if (!arquivos?.length) return;
    caminho = arquivos[0].fsPath;
  }
  const s = await examinar(caminho);
  if (s.tipo === 'invalido') { void vscode.window.showErrorMessage(s.mensagem); return; }
  await vscode.workspace.getConfiguration('enlace').update('interpretador.caminho', caminho || undefined, vscode.ConfigurationTarget.Global);
  if (s.tipo === 'ausente') void vscode.window.showWarningMessage(s.mensagem);
  else void vscode.window.showInformationMessage(s.mensagem);
}

async function executarArquivo(recurso?: vscode.Uri): Promise<void> {
  if (!vscode.workspace.isTrusted) return avisar('Só é possível executar programas em uma pasta confiável.');
  if (atual) return avisar('Já há um programa em execução. Interrompa-o antes de executar outro.');
  const execucao: Execucao = { inicio: 0, interrompida: false };
  marcar(execucao);
  try {
    const tarefa = await preparar(recurso);
    if (!tarefa) { marcar(undefined); return; }
    execucao.inicio = Date.now();
    execucao.tarefa = await vscode.tasks.executeTask(tarefa);
    if (execucao.interrompida) execucao.tarefa.terminate();
  } catch (erro) {
    marcar(undefined);
    avisar(`Não foi possível executar: ${erro instanceof Error ? erro.message : String(erro)}`);
  }
}

/** Confere arquivo e interpretador e monta a tarefa. Devolve undefined se já avisou o usuário de um problema. */
async function preparar(recurso?: vscode.Uri): Promise<vscode.Task | undefined> {
  const uri = recurso ?? vscode.window.activeTextEditor?.document.uri;
  let documento = uri && (await vscode.workspace.openTextDocument(uri));
  if (!documento || documento.languageId !== 'enlace') { avisar('Abra um arquivo .enlace para executar.'); return; }
  if (documento.uri.scheme !== 'file') { avisar('Salve o arquivo no disco antes de executar.'); return; }
  if (documento.isDirty && !(await documento.save())) { avisar('O arquivo não foi salvo, então não foi executado.'); return; }

  if (!temPrincipal(documento.getText())) {
    const programa = await escolherPrograma(documento.uri.fsPath);
    if (programa === undefined) return;
    documento = await vscode.workspace.openTextDocument(programa);
    if (documento.isDirty && !(await documento.save())) { avisar('O programa não foi salvo, então não foi executado.'); return; }
  }

  const s = await situacao();
  if (s.tipo === 'ausente' || s.tipo === 'invalido') {
    void vscode.window.showErrorMessage(s.mensagem, 'Selecionar Interpretador').then((botao) => {
      if (botao) void vscode.commands.executeCommand('enlace.selecionarInterpretador');
    });
    return;
  }

  const arquivo = documento.uri.fsPath;
  const projeto = vscode.workspace.getWorkspaceFolder(documento.uri);
  const modo = vscode.workspace.getConfiguration('enlace', documento.uri).get<string>('execucao.pastaDeTrabalho');
  const pasta = modo !== 'arquivo' && projeto ? projeto.uri.fsPath : path.dirname(arquivo);
  if (!vscode.workspace.workspaceFolders?.length && path.relative(homedir(), pasta)) { oferecerPasta(arquivo); return; }
  if (temVariavelDoEditor(s.caminho, arquivo, pasta)) { avisar("Não é possível executar: o caminho contém '${', que o VS Code trata como variável."); return; }

  // ProcessExecution com lista de argumentos: nada passa por um shell
  const tarefa = new vscode.Task({ type: 'process' }, projeto ?? vscode.TaskScope.Workspace, path.basename(arquivo), ORIGEM,
    new vscode.ProcessExecution(s.caminho, [arquivo], { cwd: pasta }), []);
  tarefa.presentationOptions = { reveal: vscode.TaskRevealKind.Always, panel: vscode.TaskPanelKind.Shared, clear: true, echo: true, focus: false, showReuseMessage: false };
  return tarefa;
}

/** O arquivo não tem 'principal'. Pergunta qual dos programas que o importam deve rodar; sem nenhum, devolve ele mesmo, e o interpretador explica. */
async function escolherPrograma(modulo: string): Promise<string | undefined> {
  const fontes = new Map<string, string>();
  const abertos = new Map(vscode.workspace.textDocuments.map((d) => [d.uri.toString(), d.getText()]));
  const achados = await vscode.workspace.findFiles('**/*.enlace', '**/node_modules/**', 2000);
  await Promise.all(achados.map(async (uri) => {
    const texto = abertos.get(uri.toString()) ?? await readFile(uri.fsPath, 'utf8').catch(() => undefined);
    if (texto !== undefined) fontes.set(uri.fsPath, texto);
  }));
  const programas = programasQueUsam(modulo, fontes);
  if (!programas.length) return modulo;
  const itens = programas.map((caminho) => ({ label: path.basename(caminho), description: vscode.workspace.asRelativePath(path.dirname(caminho)), caminho }));
  const escolha = await vscode.window.showQuickPick(itens, { title: `${path.basename(modulo)} é um módulo`, placeHolder: 'Escolha o programa que o importa para executar' });
  return escolha?.caminho;
}

/** Sem pasta aberta, o VS Code só inicia terminais na pasta pessoal, onde os arquivos do programa se perderiam. */
function oferecerPasta(arquivo: string): void {
  const abrir = 'Abrir a Pasta';
  void vscode.window.showWarningMessage('Para executar, abra a pasta do programa. O arquivo será reaberto nela.', abrir).then(async (botao) => {
    if (botao !== abrir) return;
    await memoria.update(REABRIR, arquivo);
    await vscode.commands.executeCommand('vscode.openFolder', vscode.Uri.file(path.dirname(arquivo)), { forceReuseWindow: true });
  });
}

/** Abrir uma pasta recarrega a janela e fecha o arquivo; aqui ele volta. */
async function reabrirArquivo(): Promise<void> {
  const arquivo = memoria.get<string>(REABRIR);
  const pasta = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
  if (!arquivo || !pasta || path.relative(pasta, path.dirname(arquivo))) return;
  await memoria.update(REABRIR, undefined);
  await vscode.window.showTextDocument(vscode.Uri.file(arquivo));
}

/** Ctrl+C preserva o terminal com o que o programa já mostrou; terminate() o fecharia. */
async function interromper(): Promise<void> {
  const execucao = atual;
  if (!execucao) return;
  const repetida = execucao.interrompida;
  execucao.interrompida = true;
  if (!execucao.tarefa) return; // ainda sendo preparada: executarArquivo() encerra
  const terminal = repetida ? undefined : await terminalDo(execucao.processo);
  if (!terminal) { execucao.tarefa.terminate(); return; }
  terminal.sendText('\x03', false);
  setTimeout(() => { if (atual === execucao) execucao.tarefa?.terminate(); }, 2000);
}

async function terminalDo(processo: number | undefined): Promise<vscode.Terminal | undefined> {
  if (processo === undefined) return undefined;
  for (const terminal of vscode.window.terminals) if ((await terminal.processId) === processo) return terminal;
  return undefined;
}

function encerrar(codigo: number | undefined): void {
  if (!atual) return;
  const segundos = ((Date.now() - atual.inicio) / 1000).toLocaleString('pt-BR', { maximumFractionDigits: 1, minimumFractionDigits: 1 });
  const resultado = atual.interrompida ? 'execução interrompida'
    : codigo === undefined ? 'o programa não iniciou ou foi fechado'
    : `terminou com código ${codigo}`;
  marcar(undefined);
  vscode.window.setStatusBarMessage(`Enlace: ${resultado} (${segundos} s)`, 15000);
}

function marcar(execucao: Execucao | undefined): void {
  atual = execucao;
  void vscode.commands.executeCommand('setContext', 'enlace.emExecucao', execucao !== undefined);
}

function avisar(mensagem: string): void {
  void vscode.window.showWarningMessage(mensagem);
}
