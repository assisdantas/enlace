// Um módulo não tem 'principal' e não roda sozinho: aqui se acham os programas que o importam. Só com texto e caminhos, sem o VS Code.
import * as path from 'node:path';

const PRINCIPAL = /^[ \t]*(?:privado[ \t]+)?(?:func|funcao|função)[ \t]+principal[ \t]*\(/m;
const IMPORTAR = /^[ \t]*importar[ \t]+"([^"\n]+)"/gm;

export const temPrincipal = (fonte: string): boolean => PRINCIPAL.test(fonte);

/** O mesmo arquivo escrito de outro jeito: no Windows, maiúsculas não importam. */
const chave = (arquivo: string): string => (process.platform === 'win32' ? path.normalize(arquivo).toLowerCase() : path.normalize(arquivo));

/** Os programas com 'principal' que importam `modulo`, direta ou indiretamente: os mais próximos primeiro. */
export function programasQueUsam(modulo: string, fontes: ReadonlyMap<string, string>): string[] {
  const quemImporta = new Map<string, string[]>();
  for (const [arquivo, fonte] of fontes) {
    for (const [, pedido] of fonte.matchAll(IMPORTAR)) {
      const alvo = chave(path.resolve(path.dirname(arquivo), pedido!));
      quemImporta.set(alvo, [...(quemImporta.get(alvo) ?? []), arquivo]);
    }
  }
  const vistos = new Set([chave(modulo)]), programas: string[] = [];
  let camada = [modulo];
  while (camada.length) {
    const seguinte: string[] = [];
    for (const arquivo of camada) {
      for (const outro of quemImporta.get(chave(arquivo)) ?? []) {
        if (vistos.has(chave(outro))) continue;
        vistos.add(chave(outro));
        if (temPrincipal(fontes.get(outro)!)) programas.push(outro);
        seguinte.push(outro);
      }
    }
    camada = seguinte;
  }
  return programas;
}
