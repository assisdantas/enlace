#!/usr/bin/env python3
"""Confere 'enlace --formatar'.

    python testes/formatador.py [caminho do enlace] [-g]

Com todos os programas do repositório: formatar duas vezes dá o mesmo que uma, e um programa com os espaços
bagunçados volta à mesma forma. O próprio interpretador recusa uma saída com outros tokens ou comentários.
-g grava de novo testes/formatador/esperado.enlace; confira com 'git diff'.
"""
import pathlib, random, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

RAIZ = pathlib.Path(__file__).resolve().parent.parent
argumentos = [a for a in sys.argv[1:] if a != '-g']
ENLACE = str(pathlib.Path(argumentos[0] if argumentos else 'enlace').resolve())
falhas = []


def conferir(nome, certo, detalhe=''):
    if not certo:
        falhas.append(nome)
        print(f'FALHOU {nome}: {str(detalhe)[:700]}')


def rodar(*args, entrada=b''):
    p = subprocess.run([ENLACE, '--formatar', *map(str, args)], input=entrada, capture_output=True, timeout=30)
    return p.returncode, p.stdout, p.stderr


def diferenca(a, b):
    for i, (x, y) in enumerate(zip(a.split(b'\n'), b.split(b'\n')), 1):
        if x != y:
            return f'linha {i}: {x.decode("utf-8", "replace")!r} e {y.decode("utf-8", "replace")!r}'
    return 'tamanhos diferentes'


TOKEN = re.compile(r'(?P<texto>"(?:[^"\\]|\\.)*")|(?P<coment>//[^\n]*)|(?P<quebra>\n[ ]*)|(?P<espaco>[ ]+)|(?P<nome>(?:\w|[^\x00-\x7f])+)|(?P<sinal>->|:=|==|!=|<=|>=|\.\.\.|.)', re.S)


def baguncar(fonte, sorteio):
    """Outros espaços entre os tokens, 2 colunas ou uma tabulação por nível, e linhas em branco a mais."""
    recuo, toks = sorteio.choice(['  ', '\t', '   ']), [(m.lastgroup, m[0]) for m in TOKEN.finditer(fonte)]
    saida, fundo = [], 0
    for i, (tipo, t) in enumerate(toks):
        ant, prox = toks[i - 1] if i else ('quebra', ''), toks[i + 1] if i + 1 < len(toks) else ('quebra', '')
        if tipo == 'sinal':
            fundo += (t in '([') - (t in ')]')
        if tipo == 'quebra':
            if fundo:
                saida.append('\n' + ' ' * sorteio.randrange(9))
            else:
                if ant[0] == 'quebra' or i and sorteio.random() < 0.1:
                    saida.append(' ' * sorteio.randrange(4))
                if ant[0] == 'quebra' and ant[1] == '\n' and sorteio.random() < 0.3:
                    saida.append('\n')
                saida.append('\n' + recuo * ((len(t) - 1) // 4))
        elif tipo == 'espaco':
            if prox[0] == 'coment':
                saida.append(t)
            elif {ant[0], prox[0]} <= {'nome'} or {ant[0], prox[0]} == {'nome', 'sinal'} and '.' in ant[1] + prox[1] or ant[0] == prox[0] == 'sinal':
                saida.append(' ' * sorteio.randrange(1, 4))
            else:
                saida.append(' ' * sorteio.randrange(3))
        else:
            if ant[0] not in ('quebra', 'espaco') and tipo != 'coment' and {'sinal'} <= {tipo, ant[0]} and '.' not in t + ant[1] and not (tipo == ant[0]) and sorteio.random() < 0.3:
                saida.append(' ')
            saida.append(t)
    return ''.join(saida)


programas = sorted({p for pasta in ('examples', 'testes/casos', 'testes/formatador', 'enlace-erp-lab/app', 'enlace-erp-lab/testes')
                    for p in (RAIZ / pasta).rglob('*.enlace')})
contagem = {'bagunçados': 0}


def programa(p):
    nome, original = p.relative_to(RAIZ).as_posix(), p.read_bytes()
    codigo, saida, erros = rodar('--entrada', entrada=original)
    conf = subprocess.run([ENLACE, '--verificar', '--biblioteca', '--formato', 'json', str(p)], capture_output=True).stdout
    if codigo:
        conferir(nome, not saida and erros and 'avise o projeto' not in erros.decode(), (codigo, erros))
        conferir(nome, not conf or b'"diagnosticos":[]' not in conf, 'recusou um programa certo')
        return
    codigo, de_novo, erros = rodar('--entrada', entrada=saida)
    conferir(nome, codigo == 0 and de_novo == saida, f'a segunda vez mudou: {erros or diferenca(saida, de_novo)}')
    conferir(nome, not re.search(rb'[ \t]\r?\n(?=[^"]*(?:"[^"]*"[^"]*)*$)', saida) or b'"' in saida, 'espaço no fim da linha')
    texto = saida.decode('utf-8-sig').replace('\r\n', '\n')
    if '\t' in texto:
        return
    for i in range(3):
        torto = baguncar(texto, random.Random(f'{nome}{i}'))
        codigo, volta, erros = rodar('--entrada', entrada=torto.encode())
        conferir(f'{nome} bagunçado', codigo == 0 and volta == texto.encode(), erros or diferenca(texto.encode(), volta))
        contagem['bagunçados'] += 1


with ThreadPoolExecutor(8) as ex:
    list(ex.map(programa, programas))

# as regras, uma a uma
torto, certo = RAIZ / 'testes/formatador/torto.enlace', RAIZ / 'testes/formatador/esperado.enlace'
codigo, saida, erros = rodar('--entrada', entrada=torto.read_bytes())
if '-g' in sys.argv:
    certo.write_bytes(saida)
conferir('regras', codigo == 0 and saida == certo.read_bytes().replace(b'\r\n', b'\n'), erros or diferenca(certo.read_bytes(), saida))

with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    ruim, bom, quebrado = temp / 'ação ruim.enlace', temp / 'bom.enlace', temp / 'quebrado.enlace'
    fonte = 'func principal( ) :\n  imprimir( "a\nb" )\n'
    ruim.write_bytes(b'\xef\xbb\xbf' + fonte.replace('\n', '\r\n').encode())
    bom.write_bytes(b'func principal():\n    imprimir(1)\n')
    quebrado.write_bytes(b'func principal(:\n  x\n')
    antes = ruim.read_bytes()
    codigo, saida, _ = rodar('--conferir', ruim, bom)
    conferir('conferir', codigo == 1 and saida.count(b'\n') == 1 and ruim.read_bytes() == antes, (codigo, saida))
    codigo, saida, erros = rodar(quebrado, ruim, bom)
    conferir('vários', codigo == 1 and b'quebrado' in erros and saida.count(b'\n') == 1, (codigo, saida, erros))
    conferir('marca e quebra de linha', ruim.read_bytes() == b'\xef\xbb\xbffunc principal():\r\n    imprimir("a\r\nb")\r\n', ruim.read_bytes())
    conferir('com erro, não grava', quebrado.read_bytes() == b'func principal(:\n  x\n')
    conferir('já formatado', rodar('--conferir', ruim, bom)[:2] == (0, b''))
    for args in ([], ['--conferir'], ['--outra', bom], ['--entrada', bom], [temp / 'nao_existe.enlace']):
        codigo, saida, erros = rodar(*args)
        conferir(f'uso {args}', codigo == 2 and not saida and erros, (codigo, saida, erros))
    conferir('vazio', rodar('--entrada')[:2] == (0, b''))

print('Há falhas.' if falhas else f"Formatador certo: {len(programas)} programas e {contagem['bagunçados']} com os espaços bagunçados.")
sys.exit(1 if falhas else 0)
