#!/usr/bin/env python3
"""Confere 'enlace --analisar' e '--descrever-linguagem', que os editores usam.

    python testes/analise.py [caminho do enlace] [-g]

-g grava de novo o resultado esperado de testes/analise/; confira com 'git diff'.
"""
import json, os, pathlib, random, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

RAIZ = pathlib.Path(__file__).resolve().parent.parent
argumentos = [a for a in sys.argv[1:] if a != '-g']
ENLACE = str(pathlib.Path(argumentos[0] if argumentos else 'enlace').resolve())
falhas = []


def conferir(nome, certo, detalhe=''):
    if not certo:
        falhas.append(nome)
        print(f'FALHOU {nome}: {str(detalhe)[:600]}')


def rodar(*args, entrada=b'', pasta=RAIZ):
    p = subprocess.run([ENLACE, *args], input=entrada, capture_output=True, cwd=pasta, timeout=30)
    return p.returncode, p.stdout, p.stderr


def analisar(nome, *args, abertos=None, pasta=RAIZ):
    """O documento, depois de conferir que cada trecho informado contém mesmo aquele nome."""
    entrada = b''.join(b'%d %s\n%s\n' % (len(t), c.encode(), t) for c, t in (abertos or {}).items())
    codigo, saida, erros = rodar('--analisar', *(['--abertos'] if abertos is not None else []), *args, entrada=entrada, pasta=pasta)
    try:
        doc = json.loads(saida)
        assert codigo == (1 if doc['diagnosticos'] else 0) and not erros
    except (AssertionError, ValueError, KeyError) as e:
        conferir(nome, False, f'código {codigo}, {e!r}, {erros}')
        return {'arquivos': [], 'diagnosticos': [], 'simbolos': [], 'ocorrencias': []}
    textos = []
    for a in doc['arquivos']:
        b = (abertos or {}).get(a)
        b = b if b is not None else (pasta / a).read_bytes()
        textos.append(b.removeprefix(b'\xef\xbb\xbf').replace(b'\r\n', b'\n').split(b'\n'))

    def trecho(x):
        (l, ini), (m, fim) = x['inicio'], x['fim']
        linha = textos[x['arquivo']][l - 1]
        conferir(nome, l == m and 0 <= ini <= fim <= len(linha) + 1, f'trecho fora da linha: {x}')
        return linha[ini:fim].decode('utf-8', 'replace')
    for d in doc['diagnosticos']:
        trecho(d)
    simbolos = doc['simbolos']
    for i, s in enumerate(simbolos):
        conferir(nome, s['id'] == i + 1 and trecho(s) == s['nome'], f'símbolo fora do lugar: {s}')
        conferir(nome, '::' not in s.get('tipo', ''), s)
    for o in doc['ocorrencias']:
        s = simbolos[o['simbolo'] - 1]
        conferir(nome, trecho(o) == s['nome'], f'uso fora do lugar: {o} de {s}')
        if 'ate' in s and s['classe'] == 'variavel':
            conferir(nome, s['arquivo'] == o['arquivo'] and s['inicio'][0] <= o['inicio'][0] < s['ate'], f'uso fora do alcance: {o} de {s}')
    return doc


programas = [p for pasta in ('examples', 'testes/casos', 'testes/analise', 'enlace-erp-lab/app', 'enlace-erp-lab/testes')
             for p in sorted((RAIZ / pasta).rglob('*.enlace')) if b'\0' not in p.read_bytes()]


def programa(p):
    nome = p.relative_to(RAIZ).as_posix()
    doc = analisar(nome, '--biblioteca', nome)
    _, saida, _ = rodar('--verificar', '--biblioteca', '--formato', 'json', nome)
    conferir(nome, json.loads(saida)['diagnosticos'] == doc['diagnosticos'], '--verificar mostra outros erros')
    if doc['diagnosticos']:
        return
    # sem erro, todo nome de função, tipo ou variável do arquivo tem de ser conhecido, na declaração ou no uso
    texto = re.sub(r'"(?:[^"\\]|\\.)*"|//[^\n]*', lambda m: re.sub(r'[^\n]', lambda c: ' ' * len(c[0].encode()), m[0]), p.read_text(encoding='utf-8-sig'))
    lugares = {(x['arquivo'], *x['inicio']) for x in doc['simbolos'] + doc['ocorrencias']}
    nomes = {s['nome'] for s in doc['simbolos'] if s['arquivo'] == 0 and s['classe'] in ('funcao', 'tipo', 'variavel')} - {'_'}
    for l, linha in enumerate(texto.split('\n'), 1):
        for m in re.finditer(r'(?<![\w.])[^\W\d]\w*', linha):
            # 'data' também é nome de tipo: em 'data: data', só o primeiro é uso da variável
            tipo = m[0] == 'data' and re.search(r'(:|->|<)\s?$', linha[:m.start()]) and not linha[:m.start()].endswith('< ')
            declara = m[0] in ('fixo', 'interface') and re.match(r'\s*(privado\s+)?(fixo|interface)\s+[^\W\d]', linha)   # 'fixo x := 1'
            para = m[0] in ('parar', 'continuar') and not linha[m.end():].strip() and re.search(r'(^|:)\s*$', linha[:m.start()])   # a instrução
            if m[0] in nomes and not tipo and not declara and not para:
                conferir(nome, (0, l, len(linha[:m.start()].encode())) in lugares, f'linha {l}: uso de {m[0]} não informado')


with ThreadPoolExecutor(8) as ex:
    list(ex.map(programa, programas))

# o contrato: um programa incompleto, com módulo, tem os símbolos do resto
doc = analisar('contrato', 'testes/analise/incompleto.enlace')
doc.pop('versao', None)
guardado = RAIZ / 'testes/analise/incompleto.json'
novo = '{\n' + ',\n'.join(f'"{k}": ' + ('[\n' + ',\n'.join(json.dumps(x, ensure_ascii=False) for x in v) + '\n]' if isinstance(v, list) else json.dumps(v))
                          for k, v in doc.items()) + '\n}\n'
if '-g' in sys.argv:
    guardado.write_text(novo, encoding='utf-8', newline='\n')
conferir('contrato', guardado.exists() and json.loads(guardado.read_text(encoding='utf-8')) == doc, 'diferente de testes/analise/incompleto.json')

with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    (temp / 'lib').mkdir()
    (temp / 'lib/m.enlace').write_text('func velha():\n    retornar\n', encoding='utf-8')
    (temp / 'p.enlace').write_text('isto não vale\n', encoding='utf-8')
    abertos = {'p.enlace': 'importar "lib/m.enlace" como m\nfunc principal():\n    m.ação(1)\n'.encode(), 'lib/m.enlace': 'func ação(x: inteiro):\r\n    retornar\r\n'.encode()}
    doc = analisar('abertos', 'p.enlace', abertos=abertos, pasta=temp)
    conferir('abertos', not doc['diagnosticos'] and [s['nome'] for s in doc['simbolos']] == ['m', 'ação', 'principal', 'x'] or
             sorted(s['nome'] for s in doc['simbolos']) == ['ação', 'm', 'principal', 'x'], doc)
    doc = analisar('só um aberto', 'p.enlace', abertos={'p.enlace': abertos['p.enlace']}, pasta=temp)
    conferir('só um aberto', [d['codigo'] for d in doc['diagnosticos']] == ['E3005'], doc['diagnosticos'])
    analisar('vazio', 'p.enlace', '--biblioteca', abertos={'p.enlace': b''}, pasta=temp)
    for entrada in (b'x', b'5 p.enlace\nabc\n', b'3 p.enlace\nabcd', b'999999999999999999999 p.enlace\nabc\n', b' p.enlace\n\n', b'3p.enlace\nabc\n', b'3 p.enlace'):
        codigo, saida, erros = rodar('--analisar', '--abertos', 'p.enlace', entrada=entrada, pasta=temp)
        conferir(f'entrada {entrada}', codigo == 2 and not saida and erros, (codigo, saida, erros))
    for args in ([], ['--formato', 'json', 'p.enlace'], ['nao_existe.enlace'], ['p.enlace', 'lib/m.enlace']):
        codigo, saida, erros = rodar('--analisar', *args, pasta=temp)
        conferir(f'uso {args}', codigo == 2 and not saida and erros, (codigo, saida, erros))

    # tipo com parâmetro: o que o uso definiu aparece na declaração, e um erro na linha do 'tipo' não derruba a análise
    pilha = 'tipo Pilha<T>(itens: Lista<T>)\nfunc por(self: Pilha<T>, x: T) em Pilha:\n    adicionar(self.itens, x)\nfunc principal():\n    var p := Pilha([])\n    p.por("a")\n'
    doc = analisar('genérico', 'p.enlace', abertos={'p.enlace': pilha.encode()}, pasta=temp)
    conferir('genérico', {s['nome']: s.get('tipo') for s in doc['simbolos']} | {'x': 'T', 'p': 'Pilha<texto>', 'itens': 'Lista<T>'} == {s['nome']: s.get('tipo') for s in doc['simbolos']}, doc['simbolos'])
    analisar('genérico com erro', 'p.enlace', abertos={'p.enlace': pilha.replace('Pilha<T>(', 'PilhaT>(', 1).encode()}, pasta=temp)

    # programa cortado em qualquer ponto, como enquanto alguém digita
    sorteio = random.Random(5)
    fontes = [p.read_bytes() for p in programas if p.parent.name == 'examples']

    def cortar(i):
        fonte = sorteio.choice(fontes).decode('utf-8')
        corte = sorteio.randrange(len(fonte))
        resto = fonte[fonte.find('\n', corte):] if i % 2 else ''
        analisar(f'cortado {i}', '--biblioteca', f'c{i}.enlace', abertos={f'c{i}.enlace': (fonte[:corte] + resto).encode()}, pasta=temp)
    with ThreadPoolExecutor(8) as ex:
        list(ex.map(cortar, range(300)))

codigo, saida, _ = rodar('--descrever-linguagem')
lingua = json.loads(saida)
tabelas = (RAIZ / 'src/biblioteca.c').read_text(encoding='utf-8')
conferir('linguagem', codigo == 0 and [f['nome'] for f in lingua['funcoes']] == re.findall(r'^    \{"(\w+)", "', tabelas, re.M), lingua['funcoes'])
conferir('linguagem', {'func', 'senão', 'relancar'} <= set(lingua['palavras']) and all(('livre' in f) != ('parametros' in f) for f in lingua['funcoes']), lingua)

print('Há falhas.' if falhas else f'Análise certa: {len(programas)} programas e 300 cortados.')
sys.exit(1 if falhas else 0)
