#!/usr/bin/env python3
"""Programas em várias pastas, com o mesmo módulo pedido por caminhos diferentes. testes/modulos.sh compila o interpretador que conta as
leituras, e chama este arquivo."""
import itertools
import json
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ENLACE = str(Path(sys.argv[1]).resolve())
WINDOWS = os.name == 'nt'
sys.stdout.reconfigure(encoding='utf-8')
falhas = conferidos = 0
atalhos = []


def atalho(destino, nome):
    """Uma pasta com outro nome. No Windows, uma junção, que não pede privilégio."""
    if WINDOWS:
        subprocess.run(['cmd', '/c', 'mklink', '/J', *(str(c).replace('/', '\\') for c in (nome, destino))], check=True, capture_output=True)
    else:
        os.symlink(destino, nome)
    atalhos.append(nome)


def montar(base, arquivos):
    for nome, texto in arquivos.items():
        p = base / nome
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(texto, encoding='utf-8', newline='\n')


def rodar(pasta, *args, entrada=None):
    r = subprocess.run([ENLACE, *map(str, args)], cwd=pasta, input=entrada, capture_output=True, timeout=60)
    erros = r.stderr.decode('utf-8').replace('\r\n', '\n')
    m = re.search(r'leituras: (\d+)\n$', erros)
    return r.returncode, r.stdout.decode('utf-8').replace('\r\n', '\n'), erros[:m.start()] if m else erros, int(m.group(1)) if m else -1


def igual(oque, veio, certo):
    global falhas, conferidos
    conferidos += 1
    if veio != certo:
        falhas += 1
        print(f'FALHOU {oque}\n  esperado: {certo!r}\n  veio:     {veio!r}')


def leituras(b):
    """O mesmo arquivo, por qualquer caminho, é lido uma vez."""
    montar(b, {'m.enlace': 'func oi() -> texto:\n    retornar "oi"\n', 'sub/n.enlace': 'importar "../m.enlace" como m\nfunc oi() -> texto:\n    retornar m.oi()\n'})
    atalho(b / 'sub', b / 'desvio')
    pedidos = ['m.enlace', './m.enlace', 'sub/../m.enlace', './/m.enlace', (b / 'm.enlace').as_posix()]
    if WINDOWS:
        pedidos += ['M.ENLACE', 'sub\\\\..\\\\m.enlace']
    p = ''.join(f'importar "{c}" como a{i}\n' for i, c in enumerate(pedidos)) + 'importar "sub/n.enlace" como s\nimportar "desvio/n.enlace" como d\n'
    p += 'func principal():\n    imprimir(' + ', '.join(f'a{i}.oi()' for i in range(len(pedidos))) + ', s.oi(), d.oi())\n'
    montar(b, {'p.enlace': p})
    certo = (0, ' '.join(['oi'] * (len(pedidos) + 2)) + '\n', '', 3)
    igual('caminhos diferentes', rodar(b, 'p.enlace'), certo)
    igual('caminhos diferentes, com restrição', rodar(b, '--restrito', 'p.enlace'), certo)
    igual('caminhos diferentes, de outra pasta', rodar(b / 'sub', '../p.enlace'), certo)
    # dois nomes do mesmo arquivo físico são dois módulos
    os.link(b / 'm.enlace', b / 'outro.enlace')
    montar(b, {'q.enlace': 'importar "m.enlace" como a\nimportar "outro.enlace" como b\nfunc principal():\n    imprimir(a.oi(), b.oi())\n'})
    igual('ligação física', rodar(b, 'q.enlace'), (0, 'oi oi\n', '', 3))


def camadas(b, niveis=5, por_nivel=2):
    """Cada módulo importa todos os do nível seguinte."""
    for n in range(niveis):
        for k in range(por_nivel):
            imp = ''.join(f'importar "m{n + 1}_{j}.enlace" como m{j}\n' for j in range(por_nivel)) if n + 1 < niveis else ''
            soma = ' + '.join(f'm{j}.f()' for j in range(por_nivel)) if imp else '1'
            montar(b, {f'm{n}_{k}.enlace': f'{imp}tipo T(x: inteiro)\nfunc f() -> inteiro:\n    retornar {soma}\n'})
    montar(b, {'p.enlace': ''.join(f'importar "m0_{j}.enlace" como m{j}\n' for j in range(por_nivel)) + 'func principal():\n    imprimir(m0.f())\n'})
    igual('camadas', rodar(b, 'p.enlace'), (0, f'{por_nivel ** (niveis - 1)}\n', '', niveis * por_nivel + 1))


def cem_modulos(b):
    """10 camadas de 10, em que cada módulo importa todos os da camada seguinte: com uma cópia por importação, seriam dez bilhões."""
    for n in range(10):
        for k in range(10):
            imp = ''.join(f'importar "m{n + 1}_{j}.enlace" como m{j}\n' for j in range(10)) if n < 9 else ''
            montar(b, {f'm{n}_{k}.enlace': f'{imp}tipo T(x: inteiro)\nfunc f(t: T) -> inteiro:\n    retornar {"m0.g()" if imp else "1"} + t.x\n\nfunc g() -> inteiro:\n    retornar f(T({n}))\n'})
    montar(b, {'p.enlace': ''.join(f'importar "m0_{j}.enlace" como m{j}\n' for j in range(10)) + 'func principal():\n    imprimir(m0.g())\n'})
    inicio = time.perf_counter()
    igual('cem módulos', rodar(b, 'p.enlace'), (0, '46\n', '', 101))
    print(f'cem módulos em 10 camadas: {(time.perf_counter() - inicio) * 1000:.0f} ms, com o início do processo')


def ciclos(b):
    montar(b, {'app/p.enlace': 'importar "a/x.enlace" como x\nfunc principal():\n    imprimir(1)\n',
               'app/a/x.enlace': 'importar "../volta/a/x.enlace" como x\n',
               'app/q.enlace': 'importar "a/y.enlace" como y\nfunc principal():\n    imprimir(1)\n',
               'app/a/y.enlace': 'importar "../volta/q.enlace" como q\n'})
    atalho(b / 'app', b / 'app' / 'volta')
    igual('ciclo por atalho', rodar(b, 'app/p.enlace')[:3], (1, '', "erro: app/a/x.enlace, linha 1: importação cíclica envolvendo 'app/a/x.enlace'\n"))
    igual('ciclo com o programa', rodar(b, 'app/q.enlace')[:3], (1, '', """2 erros de escrita -- o programa não foi executado:
  app/q.enlace, linha 1: importação cíclica envolvendo 'app/a/y.enlace'
  app/a/y.enlace, linha 1: importação cíclica envolvendo 'app/q.enlace'
""".replace('  app/q.enlace, ', '  ')))
    igual('ciclo com o programa por outro nome', rodar(b, 'app/volta/q.enlace')[:3], (1, '', """2 erros de escrita -- o programa não foi executado:
  linha 1: importação cíclica envolvendo 'app/volta/a/y.enlace'
  app/volta/a/y.enlace, linha 1: importação cíclica envolvendo 'app/volta/q.enlace'
"""))


def pasta_base(b):
    """Um módulo parte da pasta real dele; o programa, da pasta pela qual foi chamado."""
    montar(b, {'lib/m.enlace': 'importar "irmao.enlace" como i\nfunc f() -> texto:\n    retornar i.f()\n',
               'lib/irmao.enlace': 'func f() -> texto:\n    retornar "da lib"\n', 'real/p.enlace': 'importar "vizinho.enlace" como v\nfunc principal():\n    imprimir(v.f())\n',
               'real/vizinho.enlace': 'func f() -> texto:\n    retornar "vizinho"\n'})
    atalho(b / 'real', b / 'chamada')
    igual('programa em pasta com outro nome', rodar(b, 'chamada/p.enlace')[:3], (0, 'vizinho\n', ''))
    try:
        (b / 'app').mkdir()
        os.symlink(b / 'lib' / 'm.enlace', b / 'app' / 'm.enlace')
        os.symlink(b / 'real' / 'p.enlace', b / 'app' / 'p.enlace')
    except OSError:
        print('sem atalhos de arquivo: o sistema não deixa este usuário criar')
        return
    montar(b, {'app/vizinho.enlace': 'func f() -> texto:\n    retornar "da app"\n', 'app/q.enlace': 'importar "m.enlace" como m\nfunc principal():\n    imprimir(m.f())\n'})
    igual('módulo por atalho parte da pasta real', rodar(b, 'app/q.enlace')[:3], (0, 'da lib\n', ''))
    igual('programa por atalho parte da pasta em que foi chamado', rodar(b, 'app/p.enlace')[:3], (0, 'da app\n', ''))
    igual('módulo por atalho para fora, com restrição', rodar(b, '--restrito', 'app/q.enlace')[:3], (1, '', "erro: linha 1: sem permissão para ler 'app/m.enlace'\n"))
    igual('o mesmo, com a pasta autorizada', rodar(b, '--ler', 'lib', 'app/q.enlace')[:3], (0, 'da lib\n', ''))


def mensagens(b):
    """O lugar de um erro: a partir da pasta do programa, como foi chamada."""
    ruim = 'func f() -> inteiro:\n    retornar 1 / 0\n'
    montar(b, {'app/p.enlace': 'importar "m/n.enlace" como n\nfunc principal():\n    imprimir(n.f())\n', 'app/m/n.enlace': ruim,
               'app/q.enlace': 'importar "../comum/n.enlace" como n\nfunc principal():\n    imprimir(n.f())\n', 'comum/n.enlace': ruim})
    atalho(b / 'app', b / 'outra')
    erro = 'linha 2: divisão por zero'
    for de, arg, lugar in [('.', 'app/p.enlace', 'app/m/n.enlace'), ('app', 'p.enlace', 'm/n.enlace'), ('comum', '../app/p.enlace', '../app/m/n.enlace'),
                           ('.', 'app/q.enlace', 'comum/n.enlace'), ('app', 'q.enlace', '../comum/n.enlace'), ('.', 'outra/p.enlace', 'outra/m/n.enlace')]:
        codigo, _, erros, _ = rodar(b / de, arg)
        igual(f'lugar do erro de {arg}, em {de}', (codigo, erros), (1, f'erro: {lugar}, {erro}\n'))
    r = json.loads(rodar(b, '--analisar', 'app/q.enlace')[1])
    igual('arquivos para o editor', r['arquivos'], ['app/q.enlace', 'comum/n.enlace'])


def ordem(b):
    """A ordem dos 'importar' não muda a saída, nem os erros."""
    modulo = 'tipo Produto(valor: inteiro)\nfunc novo() -> Produto:\n    retornar Produto({n})\n\nfunc dividir(p: Produto) -> inteiro:\n    retornar p.valor / 0\n'
    montar(b, {f'{p}/m.enlace': modulo.format(n=n) for n, p in enumerate(('zebra', 'abelha', 'lobo'))})
    montar(b, {'ruim1.enlace': 'importar "abelha/m.enlace" como z\nfunc f() -> z.Produto:\n    retornar 1\n\nfunc a() -> texto:\n    retornar 2\n',
               'ruim2.enlace': 'importar "lobo/m.enlace" como z\nfunc f() -> z.Produto:\n    retornar nada\n',
               'volta1.enlace': 'importar "volta2.enlace" como v\n', 'volta2.enlace': 'importar "volta3.enlace" como v\n', 'volta3.enlace': 'importar "volta1.enlace" como v\n',
               'escrita1.enlace': 'func (\n', 'escrita2.enlace': 'importar "falta.enlace" como f\nfunc )\n'})
    grupos = {
        'saída': (['a:zebra/m', 'b:abelha/m', 'c:lobo/m'], 'imprimir(a.novo(), [b.novo()], Algo(c.novo()))\n    imprimir(b.dividir(b.novo()))', (1, 'Produto(0) [Produto(1)] Algo(Produto(2))\n')),
        'tipos': (['a:zebra/m', 'b:abelha/m', 'x:ruim2', 'y:ruim1'], 'var p: a.Produto = b.novo()\n    imprimir(p == 1)', (1, '')),
        'círculo': (['a:volta1', 'b:volta2', 'c:volta3'], 'imprimir(1)', (1, '')),
        'escrita': (['a:escrita1', 'b:escrita2', 'c:falta'], 'imprimir(1)', (1, '')),
    }
    for nome, (modulos, corpo, certo) in grupos.items():
        vistos = set()
        for lista in itertools.permutations(modulos):
            montar(b, {'p.enlace': ''.join('importar "{1}.enlace" como {0}\n'.format(*m.split(':')) for m in lista) + f'func principal():\n    {corpo}\n'})
            for args in ((), ('--verificar',)):
                codigo, saida, erros, _ = rodar(b, *args, 'p.enlace')
                # o que falta é acusado na linha do próprio 'importar'
                vistos.add((args, codigo, saida, re.sub(r'(p\.enlace:|linha )\d+(: (?:E6002: )?não foi)', r'\1N\2', erros)))
        igual(f'ordem, {nome}', len(vistos), 2)
        igual(f'resultado, {nome}', certo in {v[1:3] for v in vistos}, True)
        for v in sorted(vistos):
            if not v[0]:
                igual(f'sem nome interno nem apelido, {nome}', re.findall(r"\b\d+(?:\.|::)\w|\b[abcxyz]\.[A-Zn]", v[3]), [])
    # o texto exato, com os três tipos de mesmo nome
    montar(b, {'p.enlace': 'importar "zebra/m.enlace" como a\nimportar "abelha/m.enlace" como b\ntipo Produto(n: inteiro)\nfunc principal():\n    var p: a.Produto = b.novo()\n    p = Produto(1)\n'})
    igual('tipos de mesmo nome', rodar(b, 'p.enlace')[2], """2 erro(s) de tipo -- o programa não foi executado:
  linha 5: 'p' declarada como Produto (zebra/m.enlace), mas recebeu Produto (abelha/m.enlace)
  linha 6: 'p' é Produto (zebra/m.enlace), mas recebeu Produto (p.enlace)
""")


def editor(b):
    """O texto aberto no editor vale no lugar do arquivo, por qualquer caminho."""
    montar(b, {'app/p.enlace': 'importar "m.enlace" como m\nfunc principal():\n    m.nova()\n', 'app/m.enlace': 'func velha():\n    imprimir(1)\n'})
    atalho(b / 'app', b / 'outra')
    texto = 'func nova():\n    imprimir(1)\n'
    for caminho in ('app/m.enlace', 'outra/m.enlace', (b / 'app' / 'm.enlace').as_posix()):
        r = json.loads(rodar(b, '--analisar', '--abertos', 'app/p.enlace', entrada=f'{len(texto)} {caminho}\n{texto}\n'.encode())[1])
        igual(f'aberto como {caminho}', r['diagnosticos'], [])
    igual('salvo', [d['codigo'] for d in json.loads(rodar(b, '--analisar', 'app/p.enlace')[1])['diagnosticos']], ['E3005'])
    # ainda não foi salvo nenhuma vez
    montar(b, {'app/q.enlace': 'importar "novo.enlace" como m\nfunc principal():\n    m.nova()\n'})
    r = json.loads(rodar(b, '--analisar', '--abertos', 'app/q.enlace', entrada=f'{len(texto)} app/novo.enlace\n{texto}\n'.encode())[1])
    igual('nunca salvo', r['diagnosticos'], [])


TESTES = [leituras, camadas, cem_modulos, ciclos, pasta_base, mensagens, ordem, editor]
for teste in TESTES:
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as pasta:
        base = Path(pasta).resolve()
        teste(base)
        for nome in atalhos:   # saem antes, para nada ser apagado através deles
            os.rmdir(nome) if WINDOWS else os.unlink(nome)
        atalhos.clear()
print(f'{conferidos} conferências, {falhas} falha(s)')
sys.exit(1 if falhas else 0)
