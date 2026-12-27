// Roda dentro do VS Code (ver iniciar.ts).
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import * as path from 'node:path';
import * as vscode from 'vscode';

const projeto = vscode.workspace.workspaceFolders![0].uri.fsPath;
const caminho = (...partes: string[]) => path.join(projeto, ...partes);
const espera = (ms: number) => new Promise((r) => setTimeout(r, ms));
async function ate(condicao: () => boolean, oque: string, limite = 20000): Promise<void> {
  for (const fim = Date.now() + limite; !condicao(); await espera(50)) if (Date.now() > fim) throw new Error(`tempo esgotado: ${oque}`);
}

let iniciadas = 0;
const fins: (number | undefined)[] = [];
const avisos: string[] = [];

async function abrir(nome: string, fonte: string): Promise<vscode.TextDocument> {
  mkdirSync(path.dirname(caminho(nome)), { recursive: true });
  writeFileSync(caminho(nome), fonte);
  const documento = await vscode.workspace.openTextDocument(caminho(nome));
  await vscode.window.showTextDocument(documento);
  return documento;
}
async function executar(): Promise<number | undefined> {
  const antes = fins.length;
  await vscode.commands.executeCommand('enlace.executarArquivo');
  await ate(() => fins.length > antes, 'fim do programa');
  await espera(700);
  return fins.at(-1);
}
const grava = (arquivo: string, texto: string) => `func principal():\n    escrever_arquivo_texto("${arquivo}", "${texto}")\n`;

const testes: [string, () => Promise<void>][] = [
  ['reconhece a linguagem e não executa nada ao abrir', async () => {
    const d = await abrir('abrir.enlace', grava('nao_deveria.txt', 'x'));
    assert.equal(d.languageId, 'enlace');
    await vscode.extensions.getExtension('enlace-language.enlace-vscode')!.activate();
    await espera(1500);
    assert.equal(iniciadas, 0);
    assert(!existsSync(caminho('nao_deveria.txt')));
  }],
  ['configuração da linguagem: 4 espaços', async () => {
    const d = await vscode.workspace.openTextDocument(caminho('abrir.enlace'));
    assert.equal(vscode.workspace.getConfiguration('editor', d).get('tabSize'), 4);
  }],
  ['Enter e comentário', async () => {
    const d = await abrir('enter.enlace', 'func principal():');
    const editor = vscode.window.activeTextEditor!;
    const fim = () => { const p = d.lineAt(d.lineCount - 1).range.end; editor.selection = new vscode.Selection(p, p); };
    fim();
    // com pausa, como quem digita: em rajada, o VS Code às vezes não aplica o recuo no Enter
    for (const text of ['\n', 'imprimir("a:")', '\n', 'retornar', '\n']) {
      await vscode.commands.executeCommand('type', { text });
      await espera(200);
    }
    assert.equal(d.getText().replace(/\r/g, ''), 'func principal():\n    imprimir("a:")\n    retornar\n');
    editor.selection = new vscode.Selection(1, 4, 1, 4);
    await vscode.commands.executeCommand('editor.action.commentLine');
    assert.equal(d.lineAt(1).text, '    // imprimir("a:")');
    await d.save();
  }],
  ['executa em caminho com espaço e acento, a partir da pasta do projeto', async () => {
    await abrir('sub pasta/relatório é.enlace', grava('saída.txt', 'olá'));
    assert.equal(await executar(), 0);
    assert.equal(readFileSync(caminho('saída.txt'), 'utf8'), 'olá');
  }],
  ['pasta de trabalho "arquivo"', async () => {
    const config = vscode.workspace.getConfiguration('enlace');
    await config.update('execucao.pastaDeTrabalho', 'arquivo', vscode.ConfigurationTarget.Global);
    await abrir('sub pasta/local.enlace', grava('local.txt', 'aqui'));
    assert.equal(await executar(), 0);
    assert(existsSync(caminho('sub pasta', 'local.txt')) && !existsSync(caminho('local.txt')));
    await config.update('execucao.pastaDeTrabalho', undefined, vscode.ConfigurationTarget.Global);
  }],
  ['nome com caracteres de shell não executa outra coisa', async () => {
    await abrir("a & echo b > invadido.txt; $(x) 'c'.enlace".replace('>', process.platform === 'win32' ? '' : '>'), grava('shell.txt', 'ok'));
    assert.equal(await executar(), 0);
    assert(existsSync(caminho('shell.txt')) && !existsSync(caminho('invadido.txt')));
  }],
  ['devolve o código 1 em erro de tipo e em erro de execução', async () => {
    await abrir('tipo.enlace', 'func principal():\n    imprimir(nada_disso)\n');
    assert.equal(await executar(), 1);
    await abrir('execucao.enlace', 'func principal():\n    var l := [1]\n    imprimir(l[9])\n');
    assert.equal(await executar(), 1);
  }],
  ['salva o que foi digitado antes de executar', async () => {
    const d = await abrir('sujo.enlace', grava('sujo.txt', 'antigo'));
    const editor = vscode.window.activeTextEditor!;
    await editor.edit((e) => e.replace(new vscode.Range(0, 0, d.lineCount, 0), grava('sujo.txt', 'novo')));
    assert(d.isDirty);
    assert.equal(await executar(), 0);
    assert(!d.isDirty);
    assert.equal(readFileSync(caminho('sujo.txt'), 'utf8'), 'novo');
  }],
  ['interrompe um laço sem fim, recusa uma segunda execução e libera a próxima', async () => {
    await abrir('sem_fim.enlace', 'func principal():\n    escrever_arquivo_texto("comecou.txt", "x")\n    enquanto verdadeiro:\n        ceder\n');
    const antes = fins.length;
    const numero = iniciadas + 1;
    await vscode.commands.executeCommand('enlace.executarArquivo');
    // o arquivo pode aparecer antes do aviso do VS Code de que o programa começou
    await ate(() => existsSync(caminho('comecou.txt')) && iniciadas === numero, 'início do programa');
    // o comando fica desabilitado; chamado direto, avisa
    await vscode.commands.executeCommand('enlace.executarArquivo');
    await espera(500);
    assert.equal(iniciadas, numero);
    assert.equal(fins.length, antes);
    await vscode.commands.executeCommand('enlace.interromper');
    await ate(() => fins.length > antes, 'interrupção', 5000);
    assert(vscode.window.terminals.some((t) => t.name.includes('sem_fim')), 'o terminal com a saída foi fechado');
    await espera(700);
    await abrir('depois.enlace', grava('depois.txt', 'ok'));
    assert.equal(await executar(), 0);
  }],
  ['programas curtos em sequência não deixam a extensão presa', async () => {
    await abrir('curto.enlace', 'func principal():\n    imprimir(1)\n');
    for (let i = 0; i < 5; i++) assert.equal(await executar(), 0);
  }],
  ['recusa caminho com variável do VS Code', async () => {
    await abrir('a${command:workbench.action.closeWindow}.enlace', grava('variavel.txt', 'x'));
    const numero = iniciadas;
    await vscode.commands.executeCommand('enlace.executarArquivo');
    await espera(500);
    assert.equal(iniciadas, numero);
    assert(!existsSync(caminho('variavel.txt')));
    assert(avisos.some((a) => a.includes("contém '${'")), JSON.stringify(avisos));
  }],
  ['sem interpretador, avisa e não executa', async () => {
    const config = vscode.workspace.getConfiguration('enlace');
    const original = config.inspect<string>('interpretador.caminho')!.globalValue;
    await config.update('interpretador.caminho', caminho('nao_existe.exe'), vscode.ConfigurationTarget.Global);
    await abrir('curto.enlace', 'func principal():\n    imprimir(1)\n');
    const numero = iniciadas;
    await vscode.commands.executeCommand('enlace.executarArquivo');
    await espera(500);
    assert.equal(iniciadas, numero);
    assert(avisos.some((a) => a.includes('não existe ou não é um programa')), JSON.stringify(avisos));
    await config.update('interpretador.caminho', original, vscode.ConfigurationTarget.Global);
    assert.equal(await executar(), 0);
  }],
  ['o projeto não consegue trocar o interpretador', async () => {
    mkdirSync(caminho('.vscode'), { recursive: true });
    writeFileSync(caminho('.vscode', 'settings.json'), JSON.stringify({ 'enlace.interpretador.caminho': caminho('plantado.exe') }));
    await espera(1500);
    assert.notEqual(vscode.workspace.getConfiguration('enlace').get('interpretador.caminho'), caminho('plantado.exe'));
  }],
];

export async function run(): Promise<void> {
  vscode.tasks.onDidStartTaskProcess(() => { iniciadas++; });
  vscode.tasks.onDidEndTaskProcess((e) => { fins.push(e.exitCode); });
  const janela = vscode.window as unknown as Record<string, unknown>;
  for (const metodo of ['showErrorMessage', 'showWarningMessage']) janela[metodo] = async (mensagem: string) => { avisos.push(mensagem); };
  const falhas: string[] = [];
  console.log(`VS Code ${vscode.version}`);
  for (const [nome, teste] of testes) {
    try { await teste(); console.log(`ok ${nome}`); }
    catch (erro) { falhas.push(nome); console.log(`FALHOU ${nome}\n${erro instanceof Error ? erro.stack : erro}`); }
  }
  if (falhas.length) throw new Error(`${falhas.length} de ${testes.length} testes falharam: ${falhas.join('; ')}`);
  console.log(`Tudo certo: ${testes.length} testes.`);
}
