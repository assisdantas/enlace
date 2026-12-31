#!/usr/bin/env python3
# Erra uma letra de propósito em cada função embutida, tipo e nome de um programa, e confere se a sugestão é o nome certo (D77). Confere também
# que nomes reais e diferentes, tirados dos programas do repositório, quase nunca recebem uma sugestão.   Uso: testes/sugestoes.py [-s SEMENTE] [enlace]
import json, os, pathlib, random, re, subprocess, sys, tempfile

sys.stdout.reconfigure(encoding='utf-8')   # o console do Windows pode não ser UTF-8
RAIZ = pathlib.Path(__file__).resolve().parent.parent
args = sys.argv[1:]
semente = int(args.pop(args.index('-s') + 1)) if '-s' in args else random.randrange(10**6)
args = [a for a in args if a != '-s']
ENLACE = os.path.abspath(args[0] if args else './enlace')
sorteio = random.Random(semente)
EMBUTIDAS = re.findall(r'^    \{"(\w+)", "', (RAIZ / 'src/biblioteca.c').read_text(encoding='utf-8'), re.M)
VARIAVEIS = ['quantidade', 'preço_unitário', 'cliente', 'soma', 'nota_fiscal', 'endereço']

PALAVRAS = set(json.loads(subprocess.run([ENLACE, '--descrever-linguagem'], capture_output=True).stdout)['palavras']) | {'Algo', 'Nada', 'Ok', 'Erro'}


def errar(nome):
    i, tipo = sorteio.randrange(len(nome)), sorteio.randrange(4)
    letra = sorteio.choice('abcdefghijlmnoprstuvz')
    if tipo == 0: return nome[:i] + nome[i + 1:]
    if tipo == 1: return nome[:i] + letra + nome[i:]
    if tipo == 2: return nome[:i] + letra + nome[i + 1:]
    i = min(i, len(nome) - 2)
    return nome[:i] + nome[i + 1] + nome[i] + nome[i + 2:]


def sugestoes(pasta, nomes):
    """O que é sugerido para cada nome que não existe: {nome: sugestão ou None}."""
    r = {}
    nomes = sorted(nomes)
    for k in range(0, len(nomes), 200):   # há um máximo de erros por programa
        arquivo = pasta / 'p.enlace'
        arquivo.write_text('func principal():\n' + ''.join(f'    var {v} := 1\n' for v in VARIAVEIS)
                           + ''.join(f'    imprimir({n})\n' for n in nomes[k:k + 200]), encoding='utf-8')
        saida = subprocess.run([ENLACE, '--verificar', '--formato', 'json', arquivo], capture_output=True, timeout=30).stdout
        for d in json.loads(saida)['diagnosticos']:
            m = re.fullmatch(r"variável não definida: '([^']+)'(?:\. Você quis dizer '([^']+)'\?)?", d['mensagem'])
            if m: r[m[1]] = m[2]
            elif 'não definida' not in d['mensagem']: sys.exit(f"o programa de teste está errado: {d['mensagem']}")
    return r


falhas = 0
with tempfile.TemporaryDirectory() as t:
    pasta = pathlib.Path(t)
    # 'log1' e 'log10' são nomes diferentes de propósito: com números, não há sugestão
    certos = [n for n in EMBUTIDAS + VARIAVEIS if len(n) >= 4 and not re.search(r'\d', n)]
    todos = set(EMBUTIDAS + VARIAVEIS)
    enganos = {}
    for nome in certos:
        for _ in range(40):
            e = errar(nome)
            if e not in todos and re.fullmatch(r'[^\W\d]\w*', e): enganos.setdefault(e, set()).add(nome)
    obtidas = sugestoes(pasta, set(enganos) - PALAVRAS)
    acertos = conferidos = 0
    for engano, donos in enganos.items():
        if engano not in obtidas: continue   # virou uma palavra da linguagem
        if max(len(engano), min(map(len, donos))) < 4: continue
        conferidos += 1
        acertos += obtidas[engano] in donos
        if obtidas[engano] is None:
            falhas += 1
            print(f'FALHOU: {engano!r}, de {donos}, não teve sugestão')
    # o resto são enganos a uma letra de dois nomes, como 'seno' e 'soma': os dois servem
    if acertos < conferidos * 0.97: falhas += 1; print(f'FALHOU: só {acertos} de {conferidos} com o nome certo')
    reais = set()
    for a in [*RAIZ.glob('examples/*.enlace'), *RAIZ.glob('enlace-erp-lab/app/*.enlace')]:
        fonte = re.sub(r'//.*|"(?:\\.|[^"\\])*"', ' ', a.read_text(encoding='utf-8'))
        reais |= set(re.findall(r'[^\W\d]\w*', fonte))
    reais -= todos | PALAVRAS
    outras = {n: s for n, s in sugestoes(pasta, reais).items() if s}
    if len(outras) > len(reais) * 0.05: falhas += 1; print('FALHOU: sugestões demais para nomes diferentes')
print(f'{conferidos} enganos, {acertos} com o nome certo; {len(outras)} de {len(reais)} nomes diferentes receberam sugestão: '
      + ', '.join(f'{a} → {b}' for a, b in sorted(outras.items())[:60]) + f' (semente {semente})')
sys.exit(falhas > 0)
