#!/usr/bin/env python3
"""Gera a página da referência no site a partir de LINGUAGEM.md e confere os exemplos.

Uso: python testes/referencia.py [--conferir] [caminho/do/enlace]
  sem --conferir   confere os exemplos e grava docs/referencia/index.html
  com --conferir   só confere, sem gravar; falha se a página estiver desatualizada

Falha também se um exemplo do site, do README ou da referência não produz a saída mostrada, ou se uma palavra
reservada ou função embutida de enlace.c não está na referência. Usa só a biblioteca padrão.
"""
import html, os, re, subprocess, sys, tempfile
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
PAGINA = RAIZ / 'docs/referencia/index.html'
REPO = 'https://github.com/assisdantas/enlace/blob/main/'
falhas = []
sys.stdout.reconfigure(encoding='utf-8')
sys.stderr.reconfigure(encoding='utf-8')


def ler(caminho):
    return (RAIZ / caminho).read_text(encoding='utf-8')


codigo_c = ler('enlace.c')
bloco = lambda inicio: codigo_c.split(inicio, 1)[1].split('{NULL', 1)[0]
PALAVRAS = set(re.findall(r'\{"([^"]+)", T_', bloco('KEYWORDS[] = {')))
EMBUTIDAS = re.findall(r'\{"([^"]+)", "', bloco('BUILTINS[] = {'))
VERSAO = re.search(r'#define ENLACE_VERSAO "(.*)"', codigo_c)[1]


# ---------- exemplos ----------

def executar(enlace, pasta, nome, programa, esperado):
    (pasta / 'programa.enlace').write_text(programa, encoding='utf-8', newline='\n')
    r = subprocess.run([enlace, 'programa.enlace'], cwd=pasta, capture_output=True, timeout=20)
    obtido = (r.stdout + r.stderr).decode('utf-8').replace('\r\n', '\n').strip('\n')
    if obtido != esperado.strip('\n'):
        falhas.append(f'{nome}: a saída mudou.\n--- no texto\n{esperado}\n--- do interpretador\n{obtido}')


def blocos_de(doc):
    """(tipo, texto, linha) de cada bloco de código."""
    return [(m[1], m[2], doc[:m.start()].count('\n') + 1)
            for m in re.finditer(r'^```(\w*)\n(.*?)^```$', doc, re.M | re.S)]


def conferir_exemplos(enlace):
    total = 0
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        doc = ler('LINGUAGEM.md')
        blocos = blocos_de(doc)
        for i, (tipo, texto, linha) in enumerate(blocos):
            if tipo != 'enlace':
                continue
            onde = f'LINGUAGEM.md:{linha}'
            modulo = re.match(r'// arquivo: (\S+)\n', texto)
            if modulo:
                (temp / modulo[1]).write_text(texto, encoding='utf-8', newline='\n')
            elif i + 1 < len(blocos) and blocos[i + 1][0] == 'saida':
                executar(enlace, temp, onde, texto, blocos[i + 1][1])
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

    trechos = ' '.join(re.findall(r'`([^`\n]+)`', doc)) + ' '.join(t for tipo, t, _ in blocos if tipo == 'text')
    for p in sorted(PALAVRAS - set(re.findall(r'\w+', trechos))):
        falhas.append(f'LINGUAGEM.md: falta a palavra reservada "{p}"')
    for f in EMBUTIDAS:
        if not re.search(rf'^\|[^|]*`{f}\(', doc, re.M):
            falhas.append(f'LINGUAGEM.md: falta a função embutida "{f}" nas tabelas')
    return total


# ---------- Markdown para HTML (só o que LINGUAGEM.md usa) ----------

def colorir(texto):
    def trocar(m):
        classe = 't' if m[1] else 'c' if m[2] else 'p' if m[3] in PALAVRAS else None
        s = html.escape(m[0], quote=False)
        return f'<span class="{classe}">{s}</span>' if classe else s
    return re.sub(r'("(?:\\.|[^"\\])*")|(//.*)|([^\W\d]\w*)|[&<>]', trocar, texto)


def ancora(titulo):
    return re.sub(r'[^\w\- ]', '', titulo.lower()).replace(' ', '-')


def em_linha(texto):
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
            if destino[1:] not in ANCORAS:
                falhas.append(f'LINGUAGEM.md: o link {destino} não leva a nenhuma seção')
        elif '://' not in destino:
            if not (RAIZ / destino).exists():
                falhas.append(f'LINGUAGEM.md: o arquivo {destino} não existe')
            destino = REPO + destino
        return f'<a href="{destino}">{m[1]}</a>'
    s = re.sub(r'\[([^\]]+)\]\(([^)]+)\)', link, s)
    return re.sub('\0(\\d+)\0', lambda m: codigos[int(m[1])], s)


def converter(doc):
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
            rotulo = {'enlace': 'Exemplo de código', 'saida': 'Saída do programa'}.get(tipo, 'Texto')
            saida.append(f'<pre class="{tipo}" tabindex="0" role="region" aria-label="{rotulo}">{texto}</pre>')
        elif m := re.match(r'(#+) (.*)', l):
            n = len(m[1])
            # o título da página fica no cabeçalho
            if n > 1:
                a = ancora(m[2])
                saida.append(f'<h{n} id="{a}">{em_linha(m[2])}<a class="elo" href="#{a}" aria-label="Link para esta seção">#</a></h{n}>')
            i += 1
        elif l.startswith('|'):
            tabela = []
            while linhas[i].startswith('|'):
                tabela.append([em_linha(c.strip()) for c in linhas[i].strip('|').split('|')]); i += 1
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
            saida.append('<ul>\n' + '\n'.join(f'<li>{em_linha(t)}</li>' for t in itens) + '\n</ul>')
        elif re.match(r'[>+]|\* |\d+\. |<|\s', l):
            sys.exit(f'LINGUAGEM.md:{i + 1}: o gerador não conhece esta forma de Markdown: {l}')
        else:
            paragrafo = []
            while linhas[i].strip() and not linhas[i].startswith(('```', '|', '- ', '#')):
                paragrafo.append(linhas[i]); i += 1
            saida.append(f'<p>{em_linha(" ".join(paragrafo))}</p>')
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

doc = ler('LINGUAGEM.md')
titulos = indice(doc)
ANCORAS = [ancora(t) for _, t in titulos]
if len(set(ANCORAS)) != len(ANCORAS):
    falhas.append('LINGUAGEM.md: dois títulos iguais')
menu = '\n'.join(f'<li><a href="#{ancora(t)}">{em_linha(t)}</a></li>' for n, t in titulos if n == '##')
pagina = ler('testes/referencia.modelo.html')
for marca, valor in (('MENU', menu), ('VERSAO', VERSAO), ('CONTEUDO', converter(doc))):
    pagina = pagina.replace(f'<!--{marca}-->', valor)

if '--conferir' in sys.argv:
    if not PAGINA.exists() or PAGINA.read_text(encoding='utf-8') != pagina:
        falhas.append('A página do site está desatualizada: rode "python testes/referencia.py" e envie o resultado.')
elif not falhas:
    PAGINA.parent.mkdir(exist_ok=True)
    PAGINA.write_text(pagina, encoding='utf-8', newline='\n')

for f in falhas:
    print('FALHOU', f, '\n', file=sys.stderr)
if falhas:
    sys.exit(1)
print(f'Referência certa: {total} exemplos executados, {len(PALAVRAS)} palavras e {len(EMBUTIDAS)} funções embutidas conferidas.')
