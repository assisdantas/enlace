#!/usr/bin/env python3
"""Gera as páginas do site a partir dos documentos do projeto e confere o que elas dizem.

Uso: python testes/paginas.py [--conferir] [caminho/do/enlace]
  sem --conferir   confere e grava as páginas listadas em PAGINAS, dentro de docs/
  com --conferir   só confere, sem gravar; falha se alguma página estiver desatualizada

Falha também se um exemplo do site, do README ou da referência não produz a saída mostrada, ou se uma palavra
reservada, função embutida ou função da biblioteca não está no seu documento, ou se a página inicial e a auditoria não
batem com as versões e os defeitos registrados. Usa só a biblioteca padrão.
"""
import html, os, re, shlex, subprocess, sys, tempfile
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
# documento -> pasta em docs/, título, texto abaixo do título, descrição para buscadores
PAGINAS = {
    'LINGUAGEM.md': ('referencia', 'Referência da linguagem', 'Enlace {versao}',
                     'Tudo o que a linguagem Enlace faz hoje: sintaxe, tipos, funções embutidas, erros, módulos e tarefas, com exemplos executados.'),
    'MUDANCAS.md': ('mudancas', 'O que mudou na linguagem', 'O que é novo e o que exige ajuste, em cada versão',
                    'O que cada versão da linguagem Enlace mudou para quem escreve programas: recursos novos, ajustes necessários e exemplos de antes e depois.'),
    'INTEGRACAO.md': ('integracao', 'Enlace dentro de outro programa', 'A biblioteca em C, com exemplos em C, Python e Lazarus',
                      'Como executar regras escritas em Enlace dentro de um sistema em C, Python ou Lazarus: valores, erros, limites e permissões.'),
    'ROADMAP.md': ('versoes', 'Versões', 'O que está pronto e o que vem a seguir',
                   'O que cada versão da linguagem Enlace entrega, o que já está pronto e quando cada uma é considerada concluída.'),
    'projeto/AUDITORIA.md': ('auditoria', 'Auditoria técnica', 'O que foi encontrado no interpretador e a situação de cada defeito',
                             'Defeitos encontrados na auditoria do interpretador Enlace, com a gravidade e a situação de cada um.'),
}
REPO = 'https://github.com/assisdantas/enlace/blob/main/'
falhas = []
sys.stdout.reconfigure(encoding='utf-8')
sys.stderr.reconfigure(encoding='utf-8')


def ler(caminho):
    return (RAIZ / caminho).read_text(encoding='utf-8')


codigo_c = '\n'.join(ler(p.relative_to(RAIZ)) for p in sorted((RAIZ / 'src').iterdir()))
bloco = lambda inicio: codigo_c.split(inicio, 1)[1].split('{NULL', 1)[0]
PALAVRAS = set(re.findall(r'\{"([^"]+)", T_', bloco('KEYWORDS[] = {')))
EMBUTIDAS = re.findall(r'\{"([^"]+)", "', bloco('BUILTINS[] = {'))
VERSAO = re.search(r'#define ENLACE_VERSAO "(.*)"', codigo_c)[1]


# ---------- exemplos ----------

def executar(enlace, pasta, nome, programa, esperado, argumentos=(), digitado=''):
    (pasta / 'programa.enlace').write_text(programa, encoding='utf-8', newline='\n')
    r = subprocess.run([enlace, 'programa.enlace', *argumentos], cwd=pasta, input=digitado.encode(), capture_output=True, timeout=20)
    obtido = (r.stdout + r.stderr).decode('utf-8').replace('\r\n', '\n').strip('\n')
    if obtido != esperado.strip('\n'):
        falhas.append(f'{nome}: a saída mudou.\n--- no texto\n{esperado}\n--- do interpretador\n{obtido}')


def blocos_de(doc):
    """(tipo, texto, linha) de cada bloco de código."""
    return [(m[1], m[2], doc[:m.start()].count('\n') + 1)
            for m in re.finditer(r'^```(\w*)\n(.*?)^```$', doc, re.M | re.S)]


def conferir_digitado(enlace, site, temp, limpar):
    """O exemplo da página inicial que recebe um argumento e lê o teclado."""
    m = re.search(r'<pre class="regra"[^>]*>(.*?)</pre>.*?<pre class="digitado"[^>]*>(.*?)</pre>.*?<pre class="saida">(.*?)</pre>', site, re.S)
    programa, sessao, esperado = (limpar(t) for t in m.groups())
    comando, _, digitado = sessao.partition('\n')
    executar(enlace, temp, 'docs/index.html, exemplo digitado', programa, esperado, shlex.split(comando)[2:], digitado)


def conferir_exemplos(enlace):
    total = 0
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        for origem in ('MUDANCAS.md', 'LINGUAGEM.md'):
            doc = ler(origem)
            blocos = blocos_de(doc)
            for i, (tipo, texto, linha) in enumerate(blocos):
                if tipo != 'enlace':
                    continue
                onde = f'{origem}:{linha}'
                modulo = re.match(r'// arquivo: (\S+)\n', texto)
                if modulo:
                    (temp / modulo[1]).write_text(texto, encoding='utf-8', newline='\n')
                elif i + 1 < len(blocos) and blocos[i + 1][0] == 'saida':
                    executar(enlace, temp, onde, texto, blocos[i + 1][1])
                    total += 1
                elif i + 2 < len(blocos) and blocos[i + 1][1].startswith('./enlace programa.enlace ') and blocos[i + 2][0] == 'saida':
                    comando, _, digitado = blocos[i + 1][1].partition('\n')   # e, nas linhas seguintes, o que é digitado
                    executar(enlace, temp, onde, texto, blocos[i + 2][1], shlex.split(comando)[2:], digitado)
                    total += 1
                else:
                    falhas.append(f'{onde}: exemplo sem bloco "saida" logo depois')

        # no README, a saída é o bloco "text" logo depois do programa
        leia = blocos_de(ler('README.md'))
        for (tipo, texto, linha), seguinte in zip(leia, leia[1:]):
            if tipo == 'enlace' and seguinte[0] == 'text':
                executar(enlace, temp, f'README.md:{linha}', texto, seguinte[1])
                total += 1

        site = ler('docs/index.html')
        limpar = lambda s: html.unescape(re.sub(r'<[^>]+>', '', s))
        pares = re.findall(r'<pre class="codigo"[^>]*>(.*?)</pre>.*?<pre class="saida">(.*?)</pre>', site, re.S)
        pares += re.findall(r'<pre id="programa"[^>]*>(.*?)</pre>.*?<pre id="resultado"[^>]*>(.*?)</pre>', site, re.S)
        if len(pares) != site.count('<pre class="codigo"') + 1:
            falhas.append('docs/index.html: exemplo sem a saída correspondente')
        for i, (programa, saida) in enumerate(pares, 1):
            executar(enlace, temp, f'docs/index.html, exemplo {i}', limpar(programa), limpar(saida))
            total += 1

        conferir_digitado(enlace, site, temp, limpar)
        total += 1

    trechos = ' '.join(re.findall(r'`([^`\n]+)`', doc)) + ' '.join(t for tipo, t, _ in blocos if tipo == 'text')
    for p in sorted(PALAVRAS - set(re.findall(r'\w+', trechos))):
        falhas.append(f'LINGUAGEM.md: falta a palavra reservada "{p}"')
    for f in EMBUTIDAS:
        if not re.search(rf'^\|[^|]*`{f}\(', doc, re.M):
            falhas.append(f'LINGUAGEM.md: falta a função embutida "{f}" nas tabelas')
    for f in sorted(set(re.findall(r'\b(enlace_\w+)\(', ler('src/enlace_api.h')))):
        if f'`{f}(' not in ler('INTEGRACAO.md'):
            falhas.append(f'INTEGRACAO.md: falta a função "{f}" na tabela')
    return total


# ---------- versões e auditoria ----------

def conferir_versoes():
    """O resumo da página inicial precisa ter as mesmas versões, temas e descrições de ROADMAP.md."""
    roteiro = ler('ROADMAP.md')
    tabela = re.findall(r'^\| v([\d.]+) \| ([^|]+) \| ([^|]+) \|$', roteiro, re.M)
    titulos = re.findall(r'^## v([\d.]+): (.+)$', roteiro, re.M)
    if [t[:2] for t in tabela] != titulos:
        falhas.append('ROADMAP.md: a tabela e os títulos das versões não batem')
    lista = ler('docs/index.html').split('<ol class="versoes">')[1].split('</ol>')[0]
    inicio = re.findall(r'<li(?: class="atual")?><strong>([\d.]+)</strong><span>(.*?)</span><span>(.*?)</span></li>', lista)
    if inicio != tabela[:len(inicio)] or len(inicio) != lista.count('<li') or inicio[-1][0] != '1.0':
        falhas.append(f'docs/index.html: a lista de versões não bate com a tabela de ROADMAP.md\n--- site\n{inicio}\n--- ROADMAP.md\n{tabela}')


def conferir_mudancas():
    """MUDANCAS.md tem uma seção e uma linha da tabela para cada versão, da atual até a 0.7. Uma versão nova não sai sem a sua."""
    texto = ler('MUDANCAS.md')
    ordem = [v for v, _ in re.findall(r'^## v([\d.]+): (.+)$', ler('ROADMAP.md'), re.M)]
    atual = re.match(r'\d+\.\d+', VERSAO)[0]
    certas = ordem[:ordem.index(atual) + 1][::-1]
    secoes = re.findall(r'^## Versão ([\d.]+)$', texto, re.M)
    tabela = re.findall(r'^\| \[([\d.]+)\]\(#', texto, re.M)
    if secoes != certas or tabela != certas:
        falhas.append(f'MUDANCAS.md: as seções e a tabela deveriam ter as versões {", ".join(certas)}')


def conferir_extensao():
    """O site e o README dizem qual extensão acompanha qual versão do Enlace. As duas vêm do código.
    Durante o desenvolvimento, eles continuam falando da última publicada."""
    if '-' in VERSAO: return
    extensao = re.search(r'"version": "([^"]+)"', ler('tools/vscode-extension/package.json')).group(1)
    enlace = '.'.join(VERSAO.split('.')[:2])
    frase = f'A extensão {extensao} acompanha o Enlace {enlace} '
    for arquivo in ('docs/index.html', 'README.md'):
        if frase not in ler(arquivo):
            falhas.append(f'{arquivo}: falta "{frase.strip()}"; o texto sobre o VS Code está desatualizado')
    if f'Baixar a versão {enlace}<' not in ler('docs/index.html'):
        falhas.append(f'docs/index.html: o botão deveria dizer "Baixar a versão {enlace}"')


def conferir_auditoria():
    """A contagem de defeitos escrita na auditoria precisa ser a das tabelas."""
    texto = ler('projeto/AUDITORIA.md')
    situacoes = [(n, s) for n, s in re.findall(r'^\| [A-Z]\d+ \| (\S+) \|.*\| ([^|]+) \|$', texto, re.M)]
    versoes = re.findall(r'^## (v[\d.]+): ', ler('ROADMAP.md'), re.M)
    if any(s != 'Corrigido' and s not in [f'Planejado: {v}' for v in versoes] for _, s in situacoes):
        falhas.append('projeto/AUDITORIA.md: defeito sem "Corrigido" nem "Planejado: vX", com uma versão de ROADMAP.md')
    feitos = sum(s == 'Corrigido' for _, s in situacoes)
    resto = len(situacoes) - feitos
    frase = f'dos {len(situacoes)} defeitos encontrados, {feitos} estão corrigidos, inclusive todos os críticos, e {resto} {"está planejado" if resto == 1 else "estão planejados"}'
    if not resto:
        frase = f'os {len(situacoes)} defeitos encontrados estão corrigidos'
    if frase not in ' '.join(texto.split()) or any(n == 'CRÍTICO' and s != 'Corrigido' for n, s in situacoes):
        falhas.append(f'projeto/AUDITORIA.md: a contagem não bate com as tabelas; o certo: "{frase}"')


def codigos():
    """projeto/ferramentas/CODIGOS.md: o código de cada erro anterior à execução, tirado de src/."""
    achados = re.findall(r'(?:erro_fonte|anotar_erro|erro_tipo|erro_arquivo)\(en, "(E\d+)",[^"]*?"((?:[^"\\]|\\.)*)"', codigo_c)
    achados += [('E6005', re.search(r'"(função \'principal\' não encontrada): %s"', codigo_c)[1])]
    mensagens = {}
    for codigo, texto in achados:
        texto = texto.replace('\\\\', '\\').replace('%%', '%')
        if mensagens.setdefault(codigo, texto) != texto:
            falhas.append(f'src/: {codigo} usado para duas mensagens: "{mensagens[codigo]}" e "{texto}"')
    if len(set(mensagens.values())) != len(mensagens) or set(re.findall(r'"(E\d{4})"', codigo_c)) != set(mensagens):
        falhas.append('src/: mensagem com dois códigos, ou código que a lista não alcança')
    linhas = [f'| `{c}` | `{re.sub(r"%(?:s|d|c)", "…", mensagens[c])}` |' for c in sorted(mensagens)]
    return ('# Códigos de erro\n\nGerado de `src/` por `testes/paginas.py`; não edite. `…` é a parte que muda.\n\n'
            'Um código não muda de sentido nem é reaproveitado; a mensagem pode melhorar ([D33](../DECISOES.md)).\n\n'
            '| Código | Mensagem |\n|---|---|\n' + '\n'.join(linhas) + '\n')


# ---------- Markdown para HTML (só o que os documentos de PAGINAS usam) ----------

def colorir(texto):
    def trocar(m):
        classe = 't' if m[1] else 'c' if m[2] else 'p' if m[3] in PALAVRAS else None
        s = html.escape(m[0], quote=False)
        return f'<span class="{classe}">{s}</span>' if classe else s
    return re.sub(r'("(?:\\.|[^"\\])*")|(//.*)|([^\W\d]\w*)|[&<>]', trocar, texto)


def ancora(titulo):
    return re.sub(r'[^\w\- ]', '', titulo.lower()).replace(' ', '-')


def em_linha(texto, origem):
    partes = re.split(r'(`[^`]+`)', texto)
    codigos = []
    for i, p in enumerate(partes):
        if p.startswith('`') and len(p) > 2:
            codigos.append(f'<code>{html.escape(p[1:-1], quote=False)}</code>')
            partes[i] = f'\0{len(codigos) - 1}\0'
        else:
            partes[i] = html.escape(p, quote=False)
    s = ''.join(partes)
    s = re.sub(r'\*\*(.+?)\*\*', r'<strong>\1</strong>', s)

    def link(m):
        destino = m[2]
        if destino.startswith('#'):
            if destino[1:] not in ancoras[origem]:
                falhas.append(f'{origem}: o link {destino} não leva a nenhuma seção')
        elif '://' not in destino:
            destino, _, secao = destino.partition('#')
            alvo = os.path.normpath((RAIZ / origem).parent / destino)
            relativo = Path(alvo).relative_to(RAIZ).as_posix()
            if not os.path.exists(alvo):
                falhas.append(f'{origem}: o arquivo {destino} não existe')
            if secao and relativo in ancoras and secao not in ancoras[relativo]:
                falhas.append(f'{origem}: o link {destino}#{secao} não leva a nenhuma seção')
            destino = (f'../{PAGINAS[relativo][0]}/' if relativo in PAGINAS else REPO + relativo) + (f'#{secao}' if secao else '')
        return f'<a href="{destino}">{m[1]}</a>'
    s = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', link, s)
    return re.sub('\0(\\d+)\0', lambda m: codigos[int(m[1])], s)


def converter(doc, origem):
    em = lambda t: em_linha(t, origem)
    linhas, saida, i = doc.split('\n'), [], 0
    while i < len(linhas):
        l = linhas[i]
        if not l.strip():
            i += 1
        elif l.startswith('```'):
            tipo, i, corpo = l[3:], i + 1, []
            while linhas[i] != '```':
                corpo.append(linhas[i]); i += 1
            i += 1
            texto = '\n'.join(corpo)
            texto = colorir(texto) if tipo == 'enlace' else html.escape(texto, quote=False)
            rotulo = {'enlace': 'Exemplo de código', 'c': 'Exemplo de código em C', 'saida': 'Saída do programa'}.get(tipo, 'Texto')
            saida.append(f'<pre class="{tipo}" tabindex="0" role="region" aria-label="{rotulo}">{texto}</pre>')
        elif m := re.match(r'(#+) (.*)', l):
            n = len(m[1])
            # o título da página fica no cabeçalho
            if n > 1:
                a = ancora(m[2])
                saida.append(f'<h{n} id="{a}">{em(m[2])}<a class="elo" href="#{a}" aria-label="Link para esta seção">#</a></h{n}>')
            i += 1
        elif l.startswith('|'):
            tabela = []
            while linhas[i].startswith('|'):
                tabela.append([em(c.strip()) for c in linhas[i].strip('|').split('|')]); i += 1
            topo = ''.join(f'<th scope="col">{c}</th>' for c in tabela[0])
            corpo = '\n'.join('<tr>' + ''.join(f'<td>{c}</td>' for c in t) + '</tr>' for t in tabela[2:])
            saida.append(f'<div class="tabela" tabindex="0" role="region" aria-label="Tabela"><table>\n<thead><tr>{topo}</tr></thead>\n<tbody>\n{corpo}\n</tbody></table></div>')
        elif l.startswith('- '):
            itens = []
            while linhas[i].startswith(('- ', '  ')):
                if linhas[i].startswith('- '):
                    itens.append(linhas[i][2:])
                else:
                    itens[-1] += ' ' + linhas[i].strip()
                i += 1
            tarefas = all(re.match(r'\[[ x]\] ', t) for t in itens)
            if tarefas:
                itens = [('feito', 'Pronto', t[4:]) if t[1] == 'x' else ('falta', 'A fazer', t[4:]) for t in itens]
                itens = [f'<li class="{c}"><span class="oculto">{s}: </span>{em(t)}</li>' for c, s, t in itens]
            else:
                itens = [f'<li>{em(t)}</li>' for t in itens]
            saida.append(f'<ul{" class=" + chr(34) + "tarefas" + chr(34) if tarefas else ""}>\n' + '\n'.join(itens) + '\n</ul>')
        elif re.match(r'[>+]|\* |\d+\. |<|\s', l):
            sys.exit(f'{origem}:{i + 1}: o gerador não conhece esta forma de Markdown: {l}')
        else:
            paragrafo = []
            while linhas[i].strip() and not linhas[i].startswith(('```', '|', '- ', '#')):
                paragrafo.append(linhas[i]); i += 1
            saida.append(f'<p>{em(" ".join(paragrafo))}</p>')
    return '\n'.join(saida)


def indice(doc):
    sem_codigo = re.sub(r'^```.*?^```$', '', doc, flags=re.M | re.S)
    return re.findall(r'^(##+) (.*)$', sem_codigo, re.M)


# ---------- principal ----------

argumentos = [a for a in sys.argv[1:] if a != '--conferir']
enlace = Path(argumentos[0] if argumentos else RAIZ / 'enlace')
if os.name == 'nt' and enlace.suffix != '.exe':
    enlace = enlace.with_name(enlace.name + '.exe')
total = conferir_exemplos(str(enlace.resolve()))

conferir_versoes()
conferir_mudancas()
conferir_extensao()
conferir_auditoria()

docs = {origem: ler(origem) for origem in PAGINAS}
ancoras = {origem: [ancora(t) for _, t in indice(doc)] for origem, doc in docs.items()}
modelo = ler('testes/pagina.modelo.html')
geradas = {}
for origem, doc in docs.items():
    pasta, titulo, abaixo, descricao = PAGINAS[origem]
    if len(set(ancoras[origem])) != len(ancoras[origem]):
        falhas.append(f'{origem}: dois títulos iguais')
    menu = '\n'.join(f'<li><a href="#{ancora(t)}">{em_linha(t, origem)}</a></li>' for n, t in indice(doc) if n == '##')
    pagina = modelo.replace(f'<a href="../{pasta}/">', f'<a href="../{pasta}/" aria-current="page">')
    for marca, valor in (('ORIGEM', origem), ('PASTA', pasta), ('TITULO', titulo), ('ABAIXO', abaixo.format(versao=VERSAO)),
                         ('DESCRICAO', descricao), ('MENU', menu), ('CONTEUDO', converter(doc, origem))):
        pagina = pagina.replace('{{' + marca + '}}', valor)
    geradas[RAIZ / 'docs' / pasta / 'index.html'] = pagina

geradas[RAIZ / 'projeto/ferramentas/CODIGOS.md'] = codigos()

for arquivo, pagina in geradas.items():
    if '--conferir' in sys.argv:
        if not arquivo.exists() or arquivo.read_text(encoding='utf-8') != pagina:
            falhas.append(f'{arquivo.relative_to(RAIZ).as_posix()} está desatualizada: rode "python testes/paginas.py" e envie o resultado.')
    elif not falhas:
        arquivo.parent.mkdir(exist_ok=True)
        arquivo.write_text(pagina, encoding='utf-8', newline='\n')

for f in falhas:
    print('FALHOU', f, '\n', file=sys.stderr)
if falhas:
    sys.exit(1)
print(f'Páginas certas: {total} exemplos executados, {len(PALAVRAS)} palavras e {len(EMBUTIDAS)} funções embutidas conferidas.')
