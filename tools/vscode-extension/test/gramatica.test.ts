// Uso: npm run testar            (GRAVAR=1 regrava os gabaritos; confira com git diff)
import assert from 'node:assert/strict';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import * as path from 'node:path';
import { before, test } from 'node:test';
import oniguruma = require('vscode-oniguruma');
import textmate = require('vscode-textmate');

const EXTENSAO = path.resolve(__dirname, '../..');
const RAIZ = path.resolve(EXTENSAO, '../..');
const GABARITOS = path.join(EXTENSAO, 'test/gabaritos');
const ler = (...partes: string[]) => readFileSync(path.join(...partes), 'utf8').replace(/^\uFEFF/, '').replace(/\r\n/g, '\n');

type Parte = { texto: string; escopos: string[]; linha: number };
let gramatica: textmate.IGrammar;

before(async () => {
  const wasm = readFileSync(require.resolve('vscode-oniguruma/release/onig.wasm'));
  await oniguruma.loadWASM(new Uint8Array(wasm).buffer);
  const registro = new textmate.Registry({
    onigLib: Promise.resolve({
      createOnigScanner: (padroes: string[]) => new oniguruma.OnigScanner(padroes),
      createOnigString: (texto: string) => new oniguruma.OnigString(texto),
    }),
    loadGrammar: async () => {
      const arquivo = path.join(EXTENSAO, 'syntaxes/enlace.tmLanguage.json');
      return textmate.parseRawGrammar(readFileSync(arquivo, 'utf8'), arquivo);
    },
  });
  const carregada = await registro.loadGrammar('source.enlace');
  assert(carregada);
  gramatica = carregada;
});

function colorir(fonte: string): Parte[] {
  let pilha = textmate.INITIAL;
  return fonte.split('\n').flatMap((conteudo, i) => {
    const { tokens, ruleStack } = gramatica.tokenizeLine(conteudo, pilha);
    pilha = ruleStack;
    return tokens
      .map((t) => ({ texto: conteudo.slice(t.startIndex, t.endIndex), linha: i + 1, escopos: t.scopes.slice(1).map((e) => e.replace(/\.enlace$/, '')) }))
      .filter((p) => p.texto.trim() !== '');
  });
}

/** Escopo mais específico do `n`-ésimo trecho igual a `texto`. */
function escopo(fonte: string, texto: string, n = 0): string {
  const achado = colorir(fonte).filter((p) => p.texto.trim() === texto)[n];
  assert(achado, `'${texto}' não é um trecho próprio em: ${fonte}\n${JSON.stringify(colorir(fonte))}`);
  return achado.escopos.at(-1) ?? '';
}

// ---- a gramática e o interpretador conhecem as mesmas palavras ----

const nucleo = ler(RAIZ, 'src/lexador.c') + ler(RAIZ, 'src/biblioteca.c');
function tabela(inicio: string, linha: RegExp): string[] {
  const de = nucleo.indexOf(inicio);
  assert(de >= 0, `'${inicio}' não encontrado em src/`);
  return [...nucleo.slice(de, nucleo.indexOf('\n};', de)).matchAll(linha)].map((m) => m[1]);
}

test('toda palavra-chave do interpretador tem cor de palavra-chave', () => {
  const palavras = tabela('const Keyword KEYWORDS[]', /\{"([^"]+)", T_/g);
  assert(palavras.length >= 30);
  // as que não são reservadas só têm cor no começo de uma declaração, ou sozinhas na linha
  const soltas = new Set(tabela('const Keyword KEYWORDS[]', /\{"([^"]+)", T_IDENT/g));
  const sozinhas = ['parar', 'continuar'];
  for (const p of palavras) assert.match(escopo(soltas.has(p) && !sozinhas.includes(p) ? `${p} nome` : `    ${p}`, p), /^(keyword|storage|constant\.language)/, p);
});

test('a gramática não inventa palavras-chave', () => {
  const doNucleo = new Set(tabela('const Keyword KEYWORDS[]', /\{"([^"]+)", T_/g));
  const { repository } = JSON.parse(ler(EXTENSAO, 'syntaxes/enlace.tmLanguage.json'));
  const daGramatica = repository.palavras.patterns.flatMap((p: { match: string }) => /\(\?:([^()\[\]]+)\)/.exec(p.match)![1].split('|'));
  assert(daGramatica.length >= 25);
  for (const p of daGramatica) assert(doNucleo.has(p), p);
});

test('as funções embutidas coloridas são exatamente as do interpretador', () => {
  const nomes = tabela('const BuiltinDef BUILTINS[]', /\{"([^"]+)", "/g);
  assert(nomes.length >= 31);
  for (const n of nomes) assert.equal(escopo(`    ${n}(1)`, n), 'support.function.builtin', n);
  const { repository } = JSON.parse(ler(EXTENSAO, 'syntaxes/enlace.tmLanguage.json'));
  const regra = repository.expressao.patterns.find((p: { name?: string }) => p.name === 'support.function.builtin.enlace').match as string;
  assert.deepEqual(/\(\?:([^()\[\]]+)\)/.exec(regra)![1].split('|').sort(), [...nomes].sort());
});

// ---- regras escritas à mão, independentes dos gabaritos ----

const CASOS: [descricao: string, fonte: string, texto: string, escopo: string, n?: number][] = [
  ['função', 'func soma(a: inteiro64) -> texto:', 'soma', 'entity.name.function'],
  ['parâmetro', 'func soma(a: inteiro64) -> texto:', 'a', 'variable.parameter'],
  ['tipo do parâmetro', 'func soma(a: inteiro64) -> texto:', 'inteiro64', 'support.type.primitive'],
  ['retorno', 'func soma(a: inteiro64) -> texto:', 'texto', 'support.type.primitive'],
  ['dono do método', 'func soma(self: Ponto) -> Ponto em Vetor:', 'Vetor', 'entity.name.type'],
  ['em do método', 'func soma(self: Ponto) em Vetor:', 'em', 'keyword.other'],
  ['função com acento', 'função ação(preço: decimal):', 'ação', 'entity.name.function'],
  ['parâmetro com acento', 'função ação(preço: decimal):', 'preço', 'variable.parameter'],
  ['genérico aninhado', 'func f(x: Lista<Resultado<Cliente, texto>>):', 'Cliente', 'entity.name.type'],
  ['tipo de módulo', 'func f(x: geo.Vetor):', 'geo', 'entity.name.namespace'],
  ['decimal com precisão', 'var v: decimal(10, 2) = 1.5', 'decimal', 'support.type.primitive'],
  ['decimal como função', 'var v := decimal(10)', 'decimal', 'support.function.builtin'],
  ['data como tipo', 'var v: data = hoje()', 'data', 'support.type.primitive'],
  ['data como função', 'var v := data(2026, 1, 1)', 'data', 'support.function.builtin'],
  ['data como variável', 'var data := 1', 'data', 'variable.other.declaration'],
  ['valor padrão', 'func f(x: inteiro64 = 10, y: texto = "a"):', '10', 'constant.numeric.integer'],
  ['parâmetro após valor padrão', 'func f(x: inteiro64 = 10, y: texto = "a"):', 'y', 'variable.parameter'],
  ['parâmetros agrupados', 'func f(lado, altura: inteiro64, s: texto):', 'lado', 'variable.parameter'],
  ['último do grupo', 'func f(lado, altura: inteiro64, s: texto):', 'altura', 'variable.parameter'],
  ['tipo do grupo', 'func f(lado, altura: inteiro64, s: texto):', 'inteiro64', 'support.type.primitive'],
  ['campos agrupados', 'tipo Ponto(eixo, y: decimal)', 'eixo', 'variable.other.property'],
  ['variádico', 'func f(...ns: inteiro64):', 'ns', 'variable.parameter'],
  ['variável', 'var total: inteiro64 = 1', 'total', 'variable.other.declaration'],
  ['variáveis agrupadas', '    var lado, altura: Par<texto, Ponto> = x', 'altura', 'variable.other.declaration'],
  ['tipo das agrupadas', '    fixo lado, altura: Par<texto, Ponto> = x', 'Ponto', 'entity.name.type'],
  ['interface', 'interface Forma<T: Comparavel<T>>:', 'Forma', 'entity.name.type'],
  ['exigência', 'func maior<T: Comparavel<T>>(a, b: T) -> T:', 'Comparavel', 'entity.name.type'],
  ['parâmetro após exigência', 'func maior<T: Comparavel<T>>(a, b: T) -> T:', 'b', 'variable.parameter'],
  ['fixo', '    fixo total: inteiro64 = 1', 'total', 'variable.other.declaration'],
  ['fixo como nome', '    imprimir(fixo e x)', 'fixo', 'variable.other.readwrite'],
  ['parar', '    parar', 'parar', 'keyword.control'],
  ['parar depois do se', '    se x: parar  // fim', 'parar', 'keyword.control'],
  ['continuar em uma linha só', 'para cada x em l: continuar', 'continuar', 'keyword.control'],
  ['parar como nome', '    parar = 1', 'parar', 'variable.other.readwrite'],
  ['continuar como função', '    continuar()', 'continuar', 'entity.name.function.call'],
  ['parar em uma conta', '    x + parar', 'parar', 'variable.other.readwrite'],
  ['escopo como nome', '    var escopo := 1', 'escopo', 'variable.other.declaration'],
  ['escopo como tipo', 'tipo escopo(n: inteiro)', 'escopo', 'entity.name.type'],
  ['tipo de função', 'func f(g: func(texto, data) -> booleano, y: texto):', 'data', 'support.type.primitive'],
  ['func no tipo', 'func f(g: func(texto, data) -> booleano, y: texto):', 'func', 'storage.type.function', 1],
  ['parâmetro após tipo de função', 'func f(g: func(texto, data) -> booleano, y: texto):', 'y', 'variable.parameter'],
  ['campo de tipo', 'tipo Pilha<T>(itens: Lista<T>)', 'itens', 'variable.other.property'],
  ['parâmetro genérico', 'tipo Pilha<T>(itens: Lista<T>)', 'T', 'entity.name.type.parameter'],
  ['argumento nomeado', '    Ponto(x: 3, y: 4)', 'y', 'variable.parameter'],
  ['fatia não é argumento nomeado', '    f(lista[ini:fim])', 'ini', 'variable.other.readwrite'],
  ['função anônima', '    f(x, func(n: inteiro64) -> inteiro64: n * 2)', 'n', 'variable.other.readwrite', 1],
  ['campo', '    cliente.nome', 'nome', 'variable.other.property'],
  ['método', '    p.somar(1)', 'somar', 'entity.name.function.member'],
  ['campo com nome de função embutida', '    p.log', 'log', 'variable.other.property'],
  ['palavra dentro de nome', '    separar', 'separar', 'variable.other.readwrite'],
  ['palavra seguida de acento', '    não_é', 'não_é', 'variable.other.readwrite'],
  ['e lógico', '    a e b', 'e', 'keyword.operator.logical'],
  ['número com separador', '    1_000', '1_000', 'constant.numeric.integer'],
  ['apelido de módulo', 'importar "a.enlace" como geo', 'geo', 'entity.name.namespace'],
  ['escape', '    "a\\n"', '\\n', 'constant.character.escape'],
  ['escape inválido', '    "a\\q"', '\\q', 'invalid.illegal.escape'],
  ['chave literal', '    "\\{x}"', '\\{', 'constant.character.escape'],
  ['expressão no texto', '    "v {tamanho(x)}"', 'tamanho', 'support.function.builtin'],
  ['texto dentro de expressão', '    "v {f(\\"a b\\")} fim"', 'a b', 'string.quoted.double'],
  ['// dentro de texto', '    "http://a" + b', 'b', 'variable.other.readwrite'],
  ['texto após chave não fechada', '    "v {f(x" + b', 'b', 'variable.other.readwrite'],
  ['propagação', '    f(x)?', '?', 'keyword.operator.propagation'],
  ['caractere desconhecido', '    @', '@', 'invalid.illegal'],
  ['texto de várias linhas', '    "a\nb" + c', 'c', 'variable.other.readwrite'],
];
for (const [descricao, fonte, texto, esperado, n] of CASOS) test(`cor: ${descricao}`, () => assert.equal(escopo(fonte, texto, n), esperado));

// ---- gabaritos dos exemplos ----

const exemplos = readdirSync(path.join(RAIZ, 'examples')).filter((f) => f.endsWith('.enlace')).sort();

test('todo gabarito tem um exemplo', () => {
  assert.deepEqual(readdirSync(GABARITOS).filter((g) => !exemplos.includes(g.replace(/\.txt$/, ''))), []);
});
for (const exemplo of exemplos) {
  test(`gabarito: ${exemplo}`, () => {
    let linha = 0;
    const obtido = colorir(ler(RAIZ, 'examples', exemplo)).map((p) => {
      const titulo = p.linha === linha ? '' : `linha ${p.linha}\n`;
      linha = p.linha;
      return `${titulo}  ${p.texto.trim()}  ->  ${p.escopos.join(' ') || '(sem cor)'}\n`;
    }).join('');
    const gabarito = path.join(GABARITOS, `${exemplo}.txt`);
    if (process.env.GRAVAR) writeFileSync(gabarito, obtido);
    assert(existsSync(gabarito), 'sem gabarito: rode com GRAVAR=1 e confira o resultado');
    assert.equal(obtido, ler(gabarito));
  });
}

test('programas aceitos pelo interpretador não têm trecho marcado como inválido', () => {
  const casos = path.join(RAIZ, 'testes/casos');
  const invalidos = new Set(['texto_aberto.enlace', 'erros_de_escrita.enlace', 'interpolacao_sobra.enlace']);
  const programas = [...exemplos.map((e) => path.join(RAIZ, 'examples', e)),
    ...readdirSync(casos).filter((f) => f.endsWith('.enlace') && !invalidos.has(f)).map((f) => path.join(casos, f))];
  for (const programa of programas) {
    const ruins = colorir(ler(programa)).filter((p) => p.escopos.some((e) => e.startsWith('invalid')));
    assert.deepEqual(ruins, [], programa);
  }
});

// ---- indentação ----

test('Enter abre bloco depois de ":" e recua depois de retornar', () => {
  const { onEnterRules } = JSON.parse(ler(EXTENSAO, 'language-configuration.json'));
  const acao = (linha: string) => onEnterRules.find((r: { beforeText: string }) => new RegExp(r.beforeText).test(linha))?.action.indent ?? 'nenhuma';
  for (const l of ['func principal():', '    se x > 1:', '    senão:', '    senao: // caso contrário', 'privado função f():', '    para cada i em xs:', '        caso Algo(x) se x > 1:']) assert.equal(acao(l), 'indent', l);
  for (const l of ['    retornar x', '    retornar', '    relançar']) assert.equal(acao(l), 'outdent', l);
  for (const l of ['    se x: imprimir(1)', '    imprimir("a:")', '    // se x:', '    se x: imprimir("http://a")', '    retornar [', '    retornar_tudo()', '    separar:', '    var a := f(x: 1)']) assert.equal(acao(l), 'nenhuma', l);
});
