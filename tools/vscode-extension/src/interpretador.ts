// Localiza o interpretador e identifica sua versão. Sem dependência do VS Code, para poder ser testado sozinho.
import { execFile } from 'node:child_process';
import { stat } from 'node:fs/promises';
import * as path from 'node:path';
import { sabeAnalisar } from './analise.js';

/** Versões com que a extensão foi testada. */
export const VERSOES_TESTADAS = ['0.7', '0.8', '0.9', '0.10', '0.11', '0.12', '0.13'];

export type Situacao =
  | { tipo: 'ausente'; mensagem: string }
  | { tipo: 'invalido'; caminho: string; mensagem: string }
  | { tipo: 'testado' | 'nao_testado'; caminho: string; versao: string; mensagem: string };

/** Procura `enlace` no PATH. Só aceita pastas absolutas: um programa plantado na pasta do projeto não é achado. */
export async function procurarNoPath(ambiente: NodeJS.ProcessEnv, plataforma: NodeJS.Platform): Promise<string | undefined> {
  const windows = plataforma === 'win32';
  const chave = Object.keys(ambiente).find((nome) => (windows ? nome.toUpperCase() : nome) === 'PATH');
  const pastas = (chave ? ambiente[chave] ?? '' : '').split(windows ? ';' : ':');
  for (const pasta of pastas.map((p) => (windows ? p.replace(/^"(.*)"$/, '$1') : p))) {
    if (!path.isAbsolute(pasta)) continue;
    const candidato = path.join(pasta, windows ? 'enlace.exe' : 'enlace');
    if (await ehPrograma(candidato, windows)) return candidato;
  }
  return undefined;
}

async function ehPrograma(caminho: string, windows: boolean): Promise<boolean> {
  try {
    const info = await stat(caminho);
    return info.isFile() && (windows ? /\.exe$/i.test(caminho) : (info.mode & 0o111) !== 0);
  } catch {
    return false;
  }
}

/** Interpreta a resposta de `enlace --versao`. */
export function classificar(caminho: string, saida: string): Situacao {
  const versao = /^Enlace (\d+\.\d+\.\d+\S*)\s*$/.exec(saida)?.[1];
  if (!versao) return { tipo: 'invalido', caminho, mensagem: `'${caminho}' não respondeu como um interpretador Enlace 0.7 ou mais novo.` };
  if (VERSOES_TESTADAS.some((v) => versao.startsWith(v + '.'))) {
    return { tipo: 'testado', caminho, versao, mensagem: sabeAnalisar(versao) ? `Enlace ${versao}` : `Enlace ${versao}. Para ver os erros enquanto digita, use a versão 0.8 ou mais nova.` };
  }
  return { tipo: 'nao_testado', caminho, versao, mensagem: `Enlace ${versao}: esta extensão foi testada com as versões ${VERSOES_TESTADAS.join(', ').replace(/, (?=[^,]*$)/, ' e ')}. Executar deve funcionar.` };
}

/** Situação do interpretador configurado ou, sem configuração, do que estiver no PATH. */
export async function examinar(configurado: string, ambiente = process.env, plataforma = process.platform): Promise<Situacao> {
  let caminho: string | undefined = configurado.trim();
  if (caminho) {
    const invalido = (mensagem: string): Situacao => ({ tipo: 'invalido', caminho: caminho!, mensagem });
    if (!path.isAbsolute(caminho)) return invalido(`O caminho do interpretador precisa ser completo: '${caminho}'.`);
    if (!(await ehPrograma(caminho, plataforma === 'win32'))) return invalido(`O interpretador configurado não existe ou não é um programa: '${caminho}'.`);
  } else {
    caminho = await procurarNoPath(ambiente, plataforma);
    if (!caminho) return { tipo: 'ausente', mensagem: 'O interpretador do Enlace não foi encontrado nas pastas do PATH.' };
  }
  return classificar(caminho, await perguntarVersao(caminho));
}

function perguntarVersao(caminho: string): Promise<string> {
  return new Promise((resolver) => {
    try {
      execFile(caminho, ['--versao'], { timeout: 5000, maxBuffer: 4096, windowsHide: true, cwd: path.dirname(caminho) }, (erro, saida) =>
        resolver(erro ? '' : saida));
    } catch {
      resolver('');
    }
  });
}

/**
 * O VS Code troca `${...}` por variáveis e comandos ao iniciar uma tarefa. Um arquivo com esse nome
 * faria o editor executar algo que o usuário não pediu.
 */
export function temVariavelDoEditor(...caminhos: string[]): boolean {
  return caminhos.some((caminho) => caminho.includes('${'));
}
