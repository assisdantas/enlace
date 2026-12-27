// Abre um VS Code com perfil e extensões temporários e roda os testes dentro dele: com uma pasta e sem nenhuma.
//   ENLACE=caminho          interpretador (padrão: o da raiz do repositório)
//   VSCODE=caminho          usa um VS Code já instalado, em vez de baixar um
//   VERSAO_VSCODE=1.100.0   versão a baixar (padrão: a estável)
import { existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import * as path from 'node:path';
import { runTests } from '@vscode/test-electron';

async function principal(): Promise<void> {
  const extensao = path.resolve(__dirname, '../../..');
  const enlace = path.resolve(process.env.ENLACE ?? path.join(extensao, '../..', process.platform === 'win32' ? 'enlace.exe' : 'enlace'));
  if (!existsSync(enlace)) throw new Error(`interpretador não encontrado: ${enlace}`);
  // nome curto: no macOS o caminho do socket do VS Code tem limite de tamanho
  const temp = mkdtempSync(path.join(tmpdir(), 'env-'));
  const projeto = path.join(temp, 'projeto ação');
  mkdirSync(path.join(temp, 'perfil', 'User'), { recursive: true });
  mkdirSync(projeto);
  writeFileSync(path.join(temp, 'perfil', 'User', 'settings.json'), JSON.stringify({ 'enlace.interpretador.caminho': enlace, 'telemetry.telemetryLevel': 'off' }));
  delete process.env.ELECTRON_RUN_AS_NODE;
  // --user-data-dir não basta: o VS Code também grava em ~/.vscode/argv.json, comum a todos os perfis
  process.env.HOME = process.env.USERPROFILE = path.join(temp, 'pessoal');
  mkdirSync(process.env.HOME);
  // sem pasta aberta: o arquivo fica fora do projeto
  const solto = path.join(temp, 'solto ação');
  mkdirSync(solto);
  try {
    for (const abrir of [[projeto], []]) await runTests({
      vscodeExecutablePath: process.env.VSCODE || undefined,
      version: process.env.VERSAO_VSCODE || undefined,
      extensionDevelopmentPath: extensao,
      extensionTestsPath: path.join(__dirname, 'testes.js'),
      extensionTestsEnv: { ENLACE_TESTE_SOLTO: solto },
      // Sem isto, no macOS, o VS Code procura as Chaves (Keychain) na pasta pessoal temporária, não acha e para
      // num diálogo do sistema, antes do primeiro teste.
      launchArgs: [...abrir, '--use-inmemory-secretstorage', '--disable-extensions', '--user-data-dir', path.join(temp, 'perfil'), '--extensions-dir', path.join(temp, 'extensoes')],
    });
  } finally {
    try { rmSync(temp, { recursive: true, force: true, maxRetries: 10, retryDelay: 300 }); } catch { console.warn(`não foi possível apagar ${temp}`); }
  }
}
principal().catch((erro) => { console.error(erro); process.exit(1); });
