// Gera o .vsix. O formato é um zip com um manifesto; fazer aqui evita o vsce e suas mais de cem dependências.
import { readFileSync, readdirSync, writeFileSync } from 'node:fs';
import * as path from 'node:path';
import { fileURLToPath } from 'node:url';
import JSZip from 'jszip';

const raiz = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const pacote = JSON.parse(readFileSync(path.join(raiz, 'package.json'), 'utf8'));
const xml = (texto) => String(texto).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);

// lista do que entra: nada vai para o pacote sem estar aqui
const arquivos = ['package.json', 'README.md', 'CHANGELOG.md', 'LICENSE', 'language-configuration.json',
  ...['images', 'syntaxes', 'out/src'].flatMap((pasta) => readdirSync(path.join(raiz, pasta)).map((nome) => `${pasta}/${nome}`))].sort();

const manifesto = `<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="pt-BR" Id="${xml(pacote.name)}" Version="${xml(pacote.version)}" Publisher="${xml(pacote.publisher)}"/>
    <DisplayName>${xml(pacote.displayName)}</DisplayName>
    <Description xml:space="preserve">${xml(pacote.description)}</Description>
    <Tags>${xml(pacote.keywords.join(','))}</Tags>
    <Categories>${xml(pacote.categories.join(','))}</Categories>
    <GalleryFlags>Public${pacote.preview ? ' Preview' : ''}</GalleryFlags>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="${xml(pacote.engines.vscode)}"/>
      <Property Id="Microsoft.VisualStudio.Code.ExtensionDependencies" Value=""/>
      <Property Id="Microsoft.VisualStudio.Code.ExtensionPack" Value=""/>
      <Property Id="Microsoft.VisualStudio.Code.ExtensionKind" Value="${xml(pacote.extensionKind.join(','))}"/>
      <Property Id="Microsoft.VisualStudio.Code.LocalizedLanguages" Value=""/>
      <Property Id="Microsoft.VisualStudio.Services.Links.Source" Value="${xml(pacote.repository.url)}"/>
      <Property Id="Microsoft.VisualStudio.Services.Links.Support" Value="${xml(pacote.bugs.url)}"/>
    </Properties>
    <License>extension/LICENSE</License>
    <Icon>extension/${xml(pacote.icon)}</Icon>
  </Metadata>
  <Installation><InstallationTarget Id="Microsoft.VisualStudio.Code"/></Installation>
  <Dependencies/>
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.Changelog" Path="extension/CHANGELOG.md" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.License" Path="extension/LICENSE" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Icons.Default" Path="extension/${xml(pacote.icon)}" Addressable="true"/>
  </Assets>
</PackageManifest>
`;
const TIPOS = { json: 'application/json', js: 'application/javascript', md: 'text/markdown', png: 'image/png', svg: 'image/svg+xml', vsixmanifest: 'text/xml' };
const tipos = `<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">${Object.entries(TIPOS)
  .map(([extensao, tipo]) => `<Default Extension=".${extensao}" ContentType="${tipo}"/>`).join('')}<Override PartName="/extension/LICENSE" ContentType="text/plain"/></Types>
`;

const zip = new JSZip();
// data fixa: o mesmo código gera o mesmo arquivo
const opcoes = { date: new Date(Date.UTC(2026, 0, 1)), createFolders: false };
zip.file('extension.vsixmanifest', manifesto, opcoes);
zip.file('[Content_Types].xml', tipos, opcoes);
for (const arquivo of arquivos) zip.file(`extension/${arquivo}`, readFileSync(path.join(raiz, arquivo)), opcoes);

const destino = path.join(raiz, `${pacote.name}-${pacote.version}.vsix`);
writeFileSync(destino, await zip.generateAsync({ type: 'nodebuffer', compression: 'DEFLATE', compressionOptions: { level: 9 } }));
console.log(`${path.basename(destino)}: ${arquivos.length} arquivos\n  ${arquivos.join('\n  ')}`);
