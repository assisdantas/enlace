import assert from 'node:assert/strict';
import * as path from 'node:path';
import { test } from 'node:test';
import { programasQueUsam, temPrincipal } from '../src/modulo.js';

const p = (...partes: string[]) => path.join(path.resolve('/projeto'), ...partes);
const PRINCIPAL = 'func principal():\n    imprimir(1)\n';

test('reconhece principal nas três grafias, e não em comentário, texto ou nome parecido', () => {
  for (const f of ['func principal():', 'função principal():', 'x\n  funcao  principal ():', 'privado func principal():']) assert(temPrincipal(f), f);
  for (const f of ['', '// func principal():', 'func principal2():', 'func a():\n    imprimir("func principal():")', 'func f(principal: texto):']) assert(!temPrincipal(f), f);
});

test('acha os programas que importam o módulo, os mais próximos primeiro', () => {
  const fontes = new Map([
    [p('partes', 'base.enlace'), 'func b():\n'],
    [p('partes', 'meio.enlace'), 'importar "base.enlace" como b\r\nfunc m():\n'],
    [p('longe.enlace'), `importar "partes/meio.enlace" como m\n${PRINCIPAL}`],
    [p('perto.enlace'), `importar "./partes/../partes/base.enlace" como b\n${PRINCIPAL}`],
    [p('outro.enlace'), `// importar "partes/base.enlace" como b\n${PRINCIPAL}`],
  ]);
  assert.deepEqual(programasQueUsam(p('partes', 'base.enlace'), fontes), [p('perto.enlace'), p('longe.enlace')]);
  assert.deepEqual(programasQueUsam(p('partes', 'meio.enlace'), fontes), [p('longe.enlace')]);
  assert.deepEqual(programasQueUsam(p('outro.enlace'), fontes), []);
});

test('módulos que se importam em círculo não prendem a busca', () => {
  const fontes = new Map([[p('a.enlace'), 'importar "b.enlace" como b\n'], [p('b.enlace'), 'importar "a.enlace" como a\n']]);
  assert.deepEqual(programasQueUsam(p('a.enlace'), fontes), []);
});
