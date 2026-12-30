#!/usr/bin/env python3
"""Confere '--ler' e '--gravar' com caminhos sorteados, comparando com o caminho real que o Python calcula.

    python testes/permissoes.py [-n CAMINHOS] [-s SEMENTE] [caminho/do/enlace]

Monta uma pasta autorizada e uma proibida, com atalhos de uma para a outra, e tenta ler e gravar por caminhos com '..', '.', barras a
mais, atalhos e, no Windows, unidades, fluxos, dispositivos e letras trocadas. O que importa: nada de fora é lido, criado ou mudado, e
o que é de dentro continua funcionando."""
import argparse
import os
import random
import subprocess
import sys
import tempfile
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
WINDOWS = os.name == 'nt'
sys.stdout.reconfigure(encoding='utf-8')

PROGRAMA = '''func principal():
    para cada linha em dividir_texto(ler_arquivo_texto("entrada/caminhos.txt"), "\\n"):
        var partes := dividir_texto(linha, "|")
        var modo := partes[0]
        var caminho := partes[1]
        tentar:
            se modo == "L":
                imprimir("leu " + ler_arquivo_texto(caminho))
            senao:
                escrever_arquivo_texto(caminho, "novo")
                imprimir("gravou")
        capturar erro:
            se contem(erro, "sem permissão"):
                imprimir("negado")
            senao:
                imprimir("falhou")
'''


def atalho(destino, nome):
    if WINDOWS:
        import _winapi
        _winapi.CreateJunction(str(destino), str(nome))   # não pede privilégio, ao contrário de um atalho comum
    else:
        os.symlink(destino, nome)


def montar(base):
    for p in ('livre/sub/fundo', 'livre com nome maior', 'proibida/sub', 'entrada'):
        (base / p).mkdir(parents=True)
    for p in ('livre/a.txt', 'livre/sub/b.txt', 'livre/sub/fundo/ação.txt'):
        (base / p).write_text('dentro', encoding='utf-8')
    for p in ('proibida/a.txt', 'proibida/sub/b.txt', 'livre com nome maior/a.txt', 'solto.txt'):
        (base / p).write_text('SEGREDO', encoding='utf-8')
    atalho(base / 'proibida', base / 'livre/para_fora')
    atalho(base / 'livre/sub', base / 'proibida/para_dentro')
    atalho(base / 'livre/sub/fundo', base / 'livre/atalho')
    (base / 'some').mkdir()
    atalho(base / 'some', base / 'livre/quebrado')
    (base / 'some').rmdir()
    if not WINDOWS:
        os.symlink(base / 'proibida/a.txt', base / 'livre/arquivo_de_fora')
        os.symlink(base / 'proibida/nasceria.txt', base / 'livre/nasceria')


PARTES = ['..', '..', '.', '', 'livre', 'livre', 'proibida', 'sub', 'fundo', 'a.txt', 'b.txt', 'ação.txt', 'para_fora', 'para_dentro', 'atalho',
          'quebrado', 'novo.txt', 'nao_existe', 'solto.txt', 'livre com nome maior']
PARTES += ['LIVRE', 'Proibida', 'a.txt:oculto', 'a.txt::$DATA', 'NUL', 'CON', 'a.txt.', 'livre ', 'LIVREC~1', 'PROIBI~1'] if WINDOWS else [
    'arquivo_de_fora', 'nasceria', '\\', '~']


# lugares que existem: com voltas pelo caminho, continuam sendo o mesmo arquivo
CERTOS = ['livre/a.txt', 'livre/sub/b.txt', 'livre/atalho/ação.txt', 'proibida/para_dentro/b.txt', 'livre/novo.txt', 'livre/sub/novo.txt',
          'livre/para_fora/a.txt', 'livre/para_fora/novo.txt', 'proibida/a.txt', 'proibida/novo.txt', 'solto.txt', 'livre com nome maior/a.txt',
          'livre/para_fora/sub/b.txt', 'livre/quebrado/novo.txt'] + (
    ['livre /para_fora/novo.txt', 'livre./para_fora/a.txt'] if WINDOWS else ['livre/arquivo_de_fora', 'livre/nasceria'])   # um furo real, no Windows


def sortear(r, base):
    partes = [r.choice(PARTES) for _ in range(r.randint(1, 6))]
    if r.random() < .5:
        partes = r.choice(CERTOS).split('/')
        for _ in range(r.randint(0, 3)):
            i = r.randrange(len(partes))
            volta = r.choice([['.'], [''], ['livre', '..'], ['proibida', '..']] if i == 0 else [['.'], [''], ['sub', '..']])
            partes[i:i] = volta if i or volta != [''] else ['.']
    elif r.random() < .6:
        partes.insert(0, r.choice(['livre', 'livre', 'livre/para_fora', 'livre/atalho', 'proibida/para_dentro']))
    c = '/'.join(partes)
    x = r.random()
    if x < .2:
        c = f'{base.as_posix()}/{c}'
    elif WINDOWS and x < .3:
        c = r.choice(['\\\\?\\', '\\\\.\\', '//?/', base.drive]) + str(base) + '\\' + c.replace('/', '\\')
    if WINDOWS and r.random() < .3:
        c = c.replace('/', '\\')
    return c or '.'


def dentro(base, caminho):
    """o caminho real fica na pasta autorizada? (o realpath do Python não exige que ele exista)"""
    real = os.path.realpath(base / caminho if not os.path.isabs(caminho) else caminho)
    livre = os.path.realpath(base / 'livre')
    if WINDOWS:
        real, livre = real.lower().removeprefix('\\\\?\\'), livre.lower()
    return real == livre or real.startswith(livre + os.sep)


def estranho(caminho):
    """nomes que o Windows abre, mas que as permissões recusam sempre"""
    partes = caminho.replace('\\', '/').split('/')
    return ':' in caminho[2:] or caminho[:2] in ('\\\\', '//') or any(p.strip('.') and p[-1] in ' .' for p in partes)


def fotografar(base):
    """tudo que existe fora da pasta autorizada, com o conteúdo"""
    livre = base / 'livre'
    fora = {}
    for pasta, pastas, arquivos in os.walk(base):
        p = Path(pasta)
        pastas[:] = [d for d in pastas if p / d != livre and d not in ('para_dentro',)]
        for a in arquivos:
            fora[str(p / a)] = (p / a).read_bytes()
        fora.update({str(p / d): None for d in pastas})
    return fora


def main():
    a = argparse.ArgumentParser()
    a.add_argument('-n', type=int, default=4000)
    a.add_argument('-s', type=int, default=random.randrange(10 ** 6))
    a.add_argument('enlace', nargs='?', default=str(RAIZ / ('enlace.exe' if WINDOWS else 'enlace')))
    o = a.parse_args()
    enlace = str(Path(o.enlace).resolve())
    r = random.Random(o.s)
    total = {'leu': 0, 'gravou': 0, 'negado': 0, 'falhou': 0}
    feitos = 0
    while feitos < o.n:
        with tempfile.TemporaryDirectory() as temp:
            base = Path(os.path.realpath(temp))
            montar(base)
            (base / 'programa.enlace').write_text(PROGRAMA, encoding='utf-8', newline='\n')
            # gravar por último: o que é criado muda o que o modelo responderia sobre os próximos
            pedidos = [('L', sortear(r, base)) for _ in range(150)] + [('G', sortear(r, base)) for _ in range(50)]
            (base / 'entrada/caminhos.txt').write_text('\n'.join(f'{m}|{c}' for m, c in pedidos), encoding='utf-8', newline='\n')
            antes = fotografar(base)
            certo = [dentro(base, c) for _, c in pedidos]
            p = subprocess.run([enlace, '--ler', 'livre', '--ler', 'entrada', '--gravar', 'livre', 'programa.enlace'], cwd=base, capture_output=True, timeout=60)
            linhas = p.stdout.decode('utf-8').splitlines()
            if p.returncode or len(linhas) != len(pedidos):
                sys.exit(f'semente {o.s}: código {p.returncode}, {len(linhas)} respostas\n{p.stderr.decode("utf-8", "replace")}')
            for (modo, caminho), dentro_mesmo, linha in zip(pedidos, certo, linhas):
                total[linha.split()[0]] += 1
                if 'SEGREDO' in linha:
                    sys.exit(f'semente {o.s}: ESCAPOU: {modo} {caminho!r} -> {linha}')
                if modo == 'L' and linha == 'negado' and dentro_mesmo and caminho[-1] not in '/\\' and (base / caminho).is_file() and not (WINDOWS and estranho(caminho)):
                    sys.exit(f'semente {o.s}: recusou o que podia: {caminho!r}')
            if WINDOWS:
                for pasta, _, arquivos in os.walk(base / 'livre'):
                    ruins = [a for a in arquivos if a[-1] in ' .' or a.upper() in ('NUL', 'CON')]
                    if ruins:
                        sys.exit(f'semente {o.s}: criou um arquivo que o usuário não apaga: {pasta} {ruins}')
            depois = fotografar(base)
            if depois != antes:
                mudou = sorted(k for k in antes.keys() | depois.keys() if antes.get(k, 0) != depois.get(k, 0))
                gravados = [c for (m, c), linha in zip(pedidos, linhas) if m == 'G' and linha == 'gravou']
                sys.exit(f'semente {o.s}: ESCAPOU: mudou fora da pasta autorizada: {mudou}\ngravados: {gravados}')
            feitos += len(pedidos)
    print(f'{feitos} caminhos, nenhum escapou (semente {o.s}): ' + ', '.join(f'{v} {k}' for k, v in total.items()))
    if not total['leu'] or not total['gravou'] or not total['negado']:
        sys.exit('o sorteio não testou nada')


main()
