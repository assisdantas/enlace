// Roda dentro do VS Code (ver iniciar.ts).
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import * as path from 'node:path';
import * as vscode from 'vscode';

const semPasta = !vscode.workspace.workspaceFolders;
const projeto = semPasta ? process.env.ENLACE_TESTE_SOLTO! : vscode.workspace.workspaceFolders![0].uri.fsPath;
const caminho = (...partes: string[]) => path.join(projeto, ...partes);
const espera = (ms: number) => new Promise((r) => setTimeout(r, ms));
async function ate(condicao: () => boolean, oque: string, limite = 20000): Promise<void> {
  for (const fim = Date.now() + limite; !condicao(); await espera(50)) if (Date.now() > fim) throw new Error(`tempo esgotado: ${oque}`);
}

let iniciadas = 0;
const fins: (number | undefined)[] = [];
const avisos: string[] = [];
let escolha: string | undefined; // botão que o próximo aviso devolve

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

const erros = (d: vscode.Uri) => vscode.languages.getDiagnostics(d);
async function digitar(texto: string): Promise<void> {
  const editor = vscode.window.activeTextEditor!, fim = editor.document.lineAt(editor.document.lineCount - 1).range.end;
  await editor.edit((e) => e.insert(fim, texto));
}
const pedir = async <T>(comando: string, ...args: unknown[]): Promise<T> => vscode.commands.executeCommand<T>(`vscode.${comando}`, ...args);
async function sugestoes(d: vscode.TextDocument, p: vscode.Position): Promise<string[]> {
  const lista = await pedir<vscode.CompletionList>('executeCompletionItemProvider', d.uri, p);
  // sem os que o próprio VS Code tira das palavras do arquivo
  return lista.items.filter((i) => i.kind !== vscode.CompletionItemKind.Text).map((i) => (typeof i.label === 'string' ? i.label : i.label.label));
}
const MODULO = 'func dobro(n: inteiro) -> inteiro:\n    retornar n * 2\n';
const CLIENTES = 'importar "contas.enlace" como contas\ntipo Cliente(nome: texto)\n\nfunc saudar(self: Cliente) -> texto em Cliente:\n    retornar "Olá, {self.nome}"\n\n'
  + 'func principal():\n    var ação := Cliente("Ana")\n    imprimir("é", ação.nome, contas.dobro(2))\n';

const comPasta: [string, () => Promise<void>][] = [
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
  ['mostra os erros enquanto se digita, no trecho certo, sem salvar nem executar', async () => {
    const d = await abrir('digitando.enlace', 'func principal():\n    imprimir("é", 1)\n');
    await espera(800);
    assert.deepEqual(erros(d.uri), []);
    await digitar('    imprimir("é", sald)\n');
    await ate(() => erros(d.uri).length === 1, 'erro na tela');
    const [erro] = erros(d.uri);
    assert.equal(d.getText(erro.range), 'sald');
    assert.equal(erro.code, 'E3006');
    assert(d.isDirty);
    assert.equal(iniciadas, 0);
    await vscode.window.activeTextEditor!.edit((e) => e.replace(erro.range, '2'));
    await ate(() => erros(d.uri).length === 0, 'erro corrigido sumir');
    await d.save();
  }],
  ['erro em um módulo aparece no módulo, e acompanha o que ainda não foi salvo', async () => {
    const m = await abrir('contas.enlace', MODULO);
    const d = await abrir('clientes.enlace', CLIENTES);
    await espera(1000);
    assert.deepEqual([...erros(d.uri), ...erros(m.uri)], []);
    await vscode.window.showTextDocument(m);
    const troca = async (de: string, para: string) => {
      const i = m.getText().indexOf(de);
      await vscode.window.activeTextEditor!.edit((e) => e.replace(new vscode.Range(m.positionAt(i), m.positionAt(i + de.length)), para));
    };
    await troca('n * 2', 'z * 2');
    await ate(() => erros(m.uri).length === 1, 'erro no módulo');
    assert.equal(m.getText(erros(m.uri)[0].range), 'z');
    await troca('z * 2', 'n * 2');
    await troca('dobro', 'triplo');
    await ate(() => erros(d.uri).length === 1 && erros(m.uri).length === 0, 'erro em quem importa');
    assert.equal(d.getText(erros(d.uri)[0].range), 'dobro');
    await troca('triplo', 'dobro');
    await ate(() => erros(d.uri).length === 0, 'erro sumir de quem importa');
    await m.save();
  }],
  ['sugere conforme a posição, com o programa incompleto', async () => {
    const d = await abrir('clientes.enlace', CLIENTES);
    const fim = () => d.lineAt(d.lineCount - 1).range.end;
    await digitar('    ');
    const geral = await sugestoes(d, fim());
    for (const nome of ['ação', 'contas', 'Cliente', 'imprimir', 'enquanto', 'texto']) assert(geral.includes(nome), nome);
    assert(!geral.includes('nome') && !geral.includes('self') && !geral.includes('dobro'), geral.join());
    await digitar('ação.');
    assert.deepEqual((await sugestoes(d, fim())).sort(), ['nome', 'saudar']);
    await vscode.commands.executeCommand('undo');
    await digitar('contas.');
    assert.deepEqual(await sugestoes(d, fim()), ['dobro']);
    await digitar('dobro(1)\n    imprimir("ação.');
    assert.deepEqual(await sugestoes(d, fim()), []);
    await vscode.commands.executeCommand('workbench.action.files.revert');
  }],
  ['descrição, definição, usos e estrutura', async () => {
    const d = await abrir('clientes.enlace', CLIENTES);
    const em = (texto: string, depois = 0) => d.positionAt(d.getText().indexOf(texto, depois) + 1);
    const dica = await pedir<vscode.Hover[]>('executeHoverProvider', d.uri, em('dobro'));
    assert((dica[0].contents[0] as vscode.MarkdownString).value.includes('func dobro(n: inteiro) -> inteiro'));
    const embutida = await pedir<vscode.Hover[]>('executeHoverProvider', d.uri, em('imprimir'));
    assert((embutida[0].contents[0] as vscode.MarkdownString).value.includes('func imprimir(...)'));
    const [destino] = await pedir<vscode.Location[]>('executeDefinitionProvider', d.uri, em('dobro'));
    assert.equal(destino.uri.fsPath, vscode.Uri.file(caminho('contas.enlace')).fsPath);
    assert.deepEqual([destino.range.start.line, destino.range.start.character], [0, 5]);
    const usos = await pedir<vscode.Location[]>('executeReferenceProvider', d.uri, em('nome'));
    assert.deepEqual(usos.map((u) => u.range.start.line).sort(), [1, 4, 8]);
    const mapa = await pedir<vscode.DocumentSymbol[]>('executeDocumentSymbolProvider', d.uri);
    assert.deepEqual(mapa.map((s) => [s.name, s.range.end.line, s.children.map((c) => c.name)]), [['Cliente', 1, ['nome']], ['saudar', 4, []], ['principal', 8, []]]);
  }],
  ['interfaces na estrutura do arquivo e nas sugestões', async () => {
    const d = await abrir('forma.enlace', 'interface Forma:\n    func area() -> decimal\ntipo Lado(m: decimal)\nfunc area(self: Lado) -> decimal em Lado:\n    retornar self.m\nfunc ver(f: Forma):\n    imprimir(f.area())\nfunc principal():\n    ver(Lado(1.0))\n');
    const mapa = await pedir<vscode.DocumentSymbol[]>('executeDocumentSymbolProvider', d.uri);
    assert.deepEqual(mapa.map((s) => [s.name, s.kind, s.children.map((c) => c.name)]), [
      ['Forma', vscode.SymbolKind.Interface, ['area']], ['Lado', vscode.SymbolKind.Struct, ['m']], ['area', vscode.SymbolKind.Method, []],
      ['ver', vscode.SymbolKind.Function, []], ['principal', vscode.SymbolKind.Function, []]]);
    const uso = new vscode.Position(6, 15);
    const [destino] = await pedir<vscode.Location[]>('executeDefinitionProvider', d.uri, uso);
    assert.equal(destino.range.start.line, 1);
    const lista = await pedir<vscode.CompletionList>('executeCompletionItemProvider', d.uri, uso);
    assert(lista.items.some((i) => (typeof i.label === 'string' ? i.label : i.label.label) === 'area'));
  }],
  ['formata sem perder comentários, e não toca em programa com erro', async () => {
    const d = await abrir('torto.enlace', 'func principal():\n  // nota\n  imprimir( "é",1 )\n');
    await vscode.commands.executeCommand('editor.action.formatDocument');
    assert.equal(d.getText().replace(/\r/g, ''), 'func principal():\n    // nota\n    imprimir("é", 1)\n');
    await digitar('  imprimir( (\n');
    const antes = d.getText();
    await vscode.commands.executeCommand('editor.action.formatDocument');
    await espera(300);
    assert.equal(d.getText(), antes);
    await vscode.commands.executeCommand('workbench.action.files.revert');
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
  ['ao executar um módulo, oferece o programa que o importa', async () => {
    await abrir('usa_contas.enlace', `importar "partes/contas_dele.enlace" como c\n${grava('do_programa.txt', 'rodou')}`);
    await abrir('partes/contas_dele.enlace', MODULO);
    const antes = fins.length;
    const fim = vscode.commands.executeCommand('enlace.executarArquivo');
    await espera(1500);   // a lista, com o programa já marcado
    await vscode.commands.executeCommand('workbench.action.acceptSelectedQuickOpenItem');
    await fim;
    await ate(() => fins.length > antes, 'fim do programa');
    assert.equal(fins.at(-1), 0);
    assert.equal(readFileSync(caminho('do_programa.txt'), 'utf8'), 'rodou');
    await espera(700);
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
    assert.deepEqual(erros(vscode.Uri.file(caminho('tipo.enlace'))), [], 'sem interpretador, nenhum erro fica na tela');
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

const soltos: [string, () => Promise<void>][] = [
  ['sem pasta aberta, oferece abrir a do arquivo em vez de falhar', async () => {
    const comandos = vscode.commands as unknown as Record<string, unknown>;
    const original = vscode.commands.executeCommand;
    let pasta: vscode.Uri | undefined;
    // abrir a pasta de verdade fecharia a janela dos testes
    comandos.executeCommand = async (nome: string, ...args: unknown[]) => {
      if (nome === 'vscode.openFolder') pasta = args[0] as vscode.Uri;
      else return original(nome, ...args);
    };
    try {
      const d = await abrir('solto.enlace', 'func principal():\n');
      await vscode.window.activeTextEditor!.edit((e) => e.insert(new vscode.Position(1, 0), '    escrever_arquivo_texto("solto.txt", "x")\n'));
      await vscode.commands.executeCommand('enlace.executarArquivo');
      await espera(500);
      assert.equal(iniciadas, 0);
      assert(!d.isDirty, 'o arquivo precisa estar salvo antes de trocar de pasta');
      assert(avisos.some((a) => a.includes('abra a pasta do programa')), JSON.stringify(avisos));
      assert(!pasta, 'só abre a pasta se o usuário pedir');
      escolha = 'Abrir a Pasta';
      // também mostra que a primeira tentativa não deixou a extensão presa
      await vscode.commands.executeCommand('enlace.executarArquivo');
      await ate(() => pasta !== undefined, 'pedido para abrir a pasta');
      assert.equal(path.relative(pasta!.fsPath, projeto), '');
    } finally {
      comandos.executeCommand = original;
      escolha = undefined;
    }
  }],
];
const testes = semPasta ? soltos : comPasta;

export async function run(): Promise<void> {
  vscode.tasks.onDidStartTaskProcess(() => { iniciadas++; });
  vscode.tasks.onDidEndTaskProcess((e) => { fins.push(e.exitCode); });
  const janela = vscode.window as unknown as Record<string, unknown>;
  for (const metodo of ['showErrorMessage', 'showWarningMessage']) janela[metodo] = async (mensagem: string) => { avisos.push(mensagem); return escolha; };
  const falhas: string[] = [];
  console.log(`VS Code ${vscode.version}, ${semPasta ? 'sem' : 'com'} pasta aberta`);
  for (const [nome, teste] of testes) {
    try { await teste(); console.log(`ok ${nome}`); }
    catch (erro) { falhas.push(nome); console.log(`FALHOU ${nome}\n${erro instanceof Error ? erro.stack : erro}`); }
  }
  if (falhas.length) throw new Error(`${falhas.length} de ${testes.length} testes falharam: ${falhas.join('; ')}`);
  console.log(`Tudo certo: ${testes.length} testes.`);
}
