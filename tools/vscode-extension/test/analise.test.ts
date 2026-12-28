// Conversa com o interpretador real. ENLACE=caminho troca o padrão, que é o da raiz do repositório.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import * as path from 'node:path';
import { after, before, test } from 'node:test';
import * as n from '../src/analise.js';

const raiz = path.join(__dirname, '../../../..');
const REAL = path.resolve(process.env.ENLACE ?? path.join(raiz, process.platform === 'win32' ? 'enlace.exe' : 'enlace'));
const temp = mkdtempSync(path.join(tmpdir(), 'enlace-análise-'));
after(() => rmSync(temp, { recursive: true, force: true }));

const MODULO = 'func dobro(n: inteiro) -> inteiro:\n    retornar n * 2\n\nprivado func segredo():\n    imprimir(1)\n';
const FONTE = `importar "lib/contas.enlace" como contas
tipo Endereço(rua: texto)
tipo Cliente(nome: texto, endereço: Endereço)

func saudar(self: Cliente, vezes: inteiro = 1) -> texto em Cliente:
    retornar "Olá, {self.nome}"

func principal():
    var ação := Cliente("Ana", Endereço("A"))
    se verdadeiro:
        var dentro := 1
        imprimir(dentro)
    imprimir("é {ação.nome}", contas.dobro(2))
`;
const programa = path.join(temp, 'programa.enlace');
const analisar = (texto: string) => n.analisar(REAL, programa, [{ caminho: programa, texto }]);
const nomes = (s: n.Simbolo[]) => s.map((x) => x.nome).sort();
let a: n.Analise;

before(async () => {
  mkdirSync(path.join(temp, 'lib'));
  writeFileSync(path.join(temp, 'lib/contas.enlace'), MODULO);
  a = await analisar(FONTE);
});

test('versões que analisam', () => {
  assert.deepEqual(['0.7.0', '0.8.0-dev', '0.8.0', '0.10.1', '1.0.0'].map(n.sabeAnalisar), [false, true, true, true, true]);
});

test('usa o texto aberto, não o do disco', () => {
  assert.deepEqual(a.diagnosticos, []);
  assert.equal(a.arquivos.length, 2);
});

test('sugere só o que vale na posição', () => {
  assert.deepEqual(nomes(n.visiveisEm(a, [12, 8])), ['Cliente', 'Endereço', 'ação', 'contas', 'dentro', 'principal']);
  assert(!nomes(n.visiveisEm(a, [13, 4])).includes('dentro'));
  assert(!nomes(n.visiveisEm(a, [9, 4])).includes('ação'));
});

test('depois do ponto: campos, métodos e módulo', () => {
  assert.deepEqual(nomes(n.membrosDe(a, ['ação'], [13, 4])), ['endereço', 'nome', 'saudar']);
  assert.deepEqual(nomes(n.membrosDe(a, ['ação', 'endereço'], [13, 4])), ['rua']);
  assert.deepEqual(nomes(n.membrosDe(a, ['contas'], [13, 4])), ['dobro']);
  for (const caminho of [['nada'], ['dentro'], ['ação', 'nome'], ['ação', 'saudar']]) assert.deepEqual(n.membrosDe(a, caminho, [13, 4]), []);
});

test('sugere com o programa incompleto', async () => {
  const incompleto = await analisar(`${FONTE}    ação.\n`);
  assert.equal(incompleto.diagnosticos.length, 1);
  assert.deepEqual(nomes(n.membrosDe(incompleto, ['ação'], [14, 11])), ['endereço', 'nome', 'saudar']);
});

test('assinaturas', () => {
  const de = (nome: string) => n.assinatura(a, a.simbolos.find((s) => s.nome === nome)!);
  assert.equal(de('dobro'), 'func dobro(n: inteiro) -> inteiro');
  assert.equal(de('saudar'), 'func saudar(self: Cliente, vezes: inteiro (opcional)) -> texto em Cliente');
  assert.equal(de('Cliente'), 'tipo Cliente(nome: texto, endereço: Endereço)');
  assert.equal(de('ação'), 'var ação: Cliente');
  assert.equal(de('rua'), 'campo Endereço.rua: texto');
});

test('colunas com acento e com letra fora do plano básico', () => {
  assert.equal(n.colunaDoEditor('é😀x', 6), 3);
  assert.equal(n.colunaDoNucleo('é😀x', 3), 6);
  assert.equal(n.colunaDoEditor('abc', 99), 3);
});

test('texto e comentário não são código', () => {
  const casos: [string, boolean][] = [['imprimir(', true], ['imprimir("a', false], ['imprimir("a {', true], ['imprimir("a {x} b', false], ['x("a") + ', true],
    ['// nota', false], ['x("http://a") ', true], ['"a \\" b', false], ['"{f("a', false], ['"{f("a")', true]];
  for (const [texto, esperado] of casos) assert.equal(n.emCodigo(texto), esperado, texto);
});

test('formata, e não devolve nada se há erro de escrita', async () => {
  assert.equal(await n.formatar(REAL, 'func principal():\n  imprimir( "é",1 )   \n'), 'func principal():\n    imprimir("é", 1)\n');
  assert.equal(await n.formatar(REAL, 'func principal(:\n'), undefined);
});

test('descreve a linguagem', async () => {
  const l = await n.descreverLinguagem(REAL);
  assert(l.palavras.includes('senão') && l.tipos.includes('texto'));
  assert.deepEqual(l.funcoes.filter((f) => ['imprimir', 'contem', 'arredondar'].includes(f.nome)).map(n.assinaturaEmbutida), ['func imprimir(...)', 'func contem(texto, texto) -> booleano', 'func arredondar(número, [inteiro]) -> inteiro']);
});

test('interpretador que não responde como esperado', async () => {
  await assert.rejects(n.analisar(process.execPath, programa, []));
  await assert.rejects(n.analisar(path.join(temp, 'nada'), programa, []));
  const cancelar = new AbortController();
  const promessa = n.analisar(REAL, programa, [], cancelar.signal);
  cancelar.abort();
  await assert.rejects(promessa);
});

test('em todos os programas do repositório: os erros de --verificar, e cada nome usado está entre as sugestões', async () => {
  const pastas = ['examples', 'testes/casos', 'testes/casos/modulos', 'enlace-erp-lab/app'].map((p) => path.join(raiz, p));
  const arquivos = pastas.flatMap((p) => { try { return readdirSync(p).filter((f) => f.endsWith('.enlace')).map((f) => path.join(p, f)); } catch { return []; } });
  let conferidos = 0;
  for (const arquivo of arquivos) {
    const bruto = readFileSync(arquivo), texto = new TextDecoder('utf-8').decode(bruto);
    if (!Buffer.from(texto).equals(bruto)) continue; // BOM ou fora de UTF-8: o editor converte
    const r = await n.analisar(REAL, arquivo, [{ caminho: arquivo, texto }]);
    let verificado: string;
    try { verificado = execFileSync(REAL, ['--verificar', '--biblioteca', '--formato', 'json', arquivo], { encoding: 'utf8', stdio: 'pipe' }); }
    catch (erro) { verificado = (erro as { stdout: string }).stdout; }
    assert.deepEqual(r.diagnosticos, JSON.parse(verificado).diagnosticos, arquivo);
    const linhas = texto.split(/\r?\n/);
    for (const o of r.ocorrencias.filter((x) => x.arquivo === 0)) {
      const linha = linhas[o.inicio[0] - 1], antes = linha.slice(0, n.colunaDoEditor(linha, o.inicio[1]));
      const s = r.simbolos.find((x) => x.id === o.simbolo)!;
      assert.equal(linha.slice(antes.length, n.colunaDoEditor(linha, o.fim[1])), s.nome, `${arquivo}:${o.inicio}`);
      if (s.classe === 'campo' || s.classe === 'metodo' || antes.endsWith('.')) continue;
      if (s.classe === 'parametro' && /^\s*:/.test(linha.slice(antes.length + s.nome.length))) continue; // argumento com nome
      // em `var nome := aparar(nome)`, o segundo ainda é o de fora
      assert(n.visiveisEm(r, o.inicio).some((x) => x.id === s.id || (x.nome === s.nome && x.inicio[0] === o.inicio[0])), `${arquivo}:${o.inicio}: ${s.nome}`);
      conferidos++;
    }
  }
  assert(conferidos > 1000, `só ${conferidos} nomes conferidos`);
});
