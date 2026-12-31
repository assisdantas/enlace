// ENLACE=caminho aponta o interpretador real; sem ela, usa o da raiz do repositório.
import assert from 'node:assert/strict';
import { chmodSync, copyFileSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import * as path from 'node:path';
import { after, test } from 'node:test';
import { classificar, examinar, procurarNoPath, temVariavelDoEditor } from '../src/interpretador.js';

const windows = process.platform === 'win32';
const EXE = windows ? 'enlace.exe' : 'enlace';
const REAL = path.resolve(process.env.ENLACE ?? path.join(__dirname, '../../../..', EXE));
const temp = mkdtempSync(path.join(tmpdir(), 'enlace-teste-'));
after(() => rmSync(temp, { recursive: true, force: true }));

test('ausente: sem configuração e sem nada no PATH', async () => {
  const s = await examinar('', { PATH: temp });
  assert.equal(s.tipo, 'ausente');
  assert.match(s.mensagem, /não foi encontrado/);
});

test('0.7 a 0.13: reconhecidos, e só a 0.7 fica sem erros durante a digitação', async () => {
  const s = await examinar(REAL);
  assert.equal(s.tipo, 'testado', s.mensagem);
  assert.match(s.mensagem, /^Enlace 0\.12\.\d+\S*$/);
  assert.match(classificar('/x/enlace', 'Enlace 0.7.0\n').mensagem, /use a versão 0\.8/);
  assert.equal(classificar('/x/enlace', 'Enlace 0.7.0\n').tipo, 'testado');
});

test('versão desconhecida: mensagem própria, e continua utilizável', () => {
  for (const versao of ['0.14.0', '0.1.0', '0.70.1', '0.80.0', '1.0.0']) {
    const s = classificar('/x/enlace', `Enlace ${versao}\r\n`);
    assert.equal(s.tipo, 'nao_testado');
    assert(s.mensagem.includes(versao) && s.mensagem.includes('testada com as versões 0.7, 0.8, 0.9, 0.10, 0.11, 0.12 e 0.13'));
  }
});

test('resposta que não é do Enlace é recusada', () => {
  for (const saida of ['', 'v24.1.0', 'Enlace', 'Enlace 0.7', 'erro: Enlace 0.7.0']) assert.equal(classificar('/x', saida).tipo, 'invalido', saida);
});

test('outro programa no lugar do interpretador é recusado', async () => {
  assert.equal((await examinar(process.execPath)).tipo, 'invalido');
});

test('caminho relativo, pasta e arquivo inexistente são recusados', async () => {
  assert.match((await examinar(EXE)).mensagem, /precisa ser completo/);
  assert.match((await examinar(temp)).mensagem, /não existe ou não é um programa/);
  assert.match((await examinar(path.join(temp, 'nada'))).mensagem, /não existe ou não é um programa/);
});

test('acha no PATH, em pasta com espaço e acento', async () => {
  const pasta = path.join(temp, 'instalação do enlace');
  mkdirSync(pasta);
  copyFileSync(REAL, path.join(pasta, EXE));
  chmodSync(path.join(pasta, EXE), 0o755);
  const ambiente = { [windows ? 'Path' : 'PATH']: [path.join(temp, 'nao_existe'), pasta].join(path.delimiter) };
  assert.equal(await procurarNoPath(ambiente, process.platform), path.join(pasta, EXE));
  assert.equal((await examinar('', ambiente)).tipo, 'testado');
});

test('ignora pastas relativas do PATH, que dependeriam da pasta do projeto', async () => {
  const anterior = process.cwd();
  process.chdir(temp);
  try {
    mkdirSync('bin');
    writeFileSync(path.join('bin', EXE), '', { mode: 0o755 });
    assert.equal(await procurarNoPath({ PATH: ['bin', '.', ''].join(path.delimiter) }, process.platform), undefined);
  } finally {
    process.chdir(anterior);
  }
});

test('reconhece variável do editor no caminho', () => {
  assert(temVariavelDoEditor('/a/${command:x}.enlace'));
  assert(!temVariavelDoEditor('/a/$b {c}.enlace'));
});
