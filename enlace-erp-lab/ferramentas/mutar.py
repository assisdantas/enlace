"""Estraga programas válidos ao acaso e confere se o interpretador sempre termina de forma limpa.

Uso: python mutar.py INTERPRETADOR [-n QUANTIDADE] [--semente S] [--parte I/N] [--processos P]

Aprovado: código 0, 1 ou 3, alguma mensagem quando o código não é 0 e fim dentro do tempo. Cada programa roda com --memoria e --tempo,
e o código 3 é o de quem passa deles.
A mesma semente gera as mesmas mutações. --parte I/N executa só uma fatia delas, para dividir o trabalho.
Os casos que fogem disso ficam em relatorio/mutacoes/, para análise, e a diferença para o original é mostrada.
Quando o tempo acaba, um erro de tipo é acrescentado ao arquivo: se ele é relatado logo, a leitura e a checagem
terminam, e a demora é da execução (em geral, um laço cuja parada a mutação apagou).
"""
import argparse, collections, concurrent.futures, difflib, pathlib, random, subprocess, sys, tempfile

LAB = pathlib.Path(__file__).resolve().parent.parent
PEDACOS = [b'(', b')', b'[', b']', b'"', b'{', b'}', b':', b'?', b'\\', b'\t', b'\xff', b'\x00', b'...', b' 9', b'\n']


def mutar(texto, sorteio):
    s = bytearray(texto)
    for _ in range(sorteio.randint(1, 3)):
        if not s:
            s = bytearray(b'x')
        i, tipo = sorteio.randrange(len(s)), sorteio.randrange(6)
        if tipo == 0:
            del s[i]
        elif tipo == 1:
            del s[i:i + sorteio.randint(1, 40)]
        elif tipo == 2:
            s[i:i] = sorteio.choice(PEDACOS)
        elif tipo == 3:
            s = s[:i]
        elif tipo == 4:
            j = sorteio.randrange(len(s))
            s[i:i] = s[j:j + 30]
        else:
            s[i] = sorteio.randrange(256)
    return bytes(s)


SONDA = b'\nfunc zz_sonda() -> inteiro:\n    retornar "x"\n'


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    a = argparse.ArgumentParser()
    a.add_argument('interpretador')
    a.add_argument('-n', type=int, default=10000)
    a.add_argument('--semente', type=int, default=20261227)
    a.add_argument('--parte', default='1/1')
    a.add_argument('--processos', type=int, default=8)
    a.add_argument('--tempo', type=float, default=10)
    o = a.parse_args()
    parte, partes = map(int, o.parte.split('/'))
    interp = [str(pathlib.Path(o.interpretador).resolve()), '--memoria', '500', '--tempo', str(max(1, int(o.tempo / 3)))]

    raiz = LAB.parent
    pastas = [raiz / 'examples', raiz / 'testes' / 'casos', LAB / 'app', LAB / 'cenarios', LAB / 'testes']
    # Ordem fixa e quebras de linha iguais: a semente vale em qualquer sistema.
    arquivos = sorted((f for p in pastas if p.is_dir() for f in p.rglob('*.enlace')), key=lambda f: f.relative_to(raiz).as_posix())
    fontes = [t for t in (f.read_bytes().replace(b'\r\n', b'\n') for f in arquivos) if len(t) < 20000]

    with tempfile.TemporaryDirectory() as pasta:
        def executar(k):
            sorteio = random.Random(f'{o.semente}/{k}')
            original = sorteio.choice(fontes)
            texto = mutar(original, sorteio)
            caso = pathlib.Path(pasta, str(k))
            caso.mkdir()
            fonte = caso / 'm.enlace'
            fonte.write_bytes(texto)
            try:
                p = subprocess.run([*interp, str(fonte)], stdin=subprocess.DEVNULL, capture_output=True, timeout=o.tempo, cwd=caso)
                codigo, limpo = p.returncode, p.returncode == 0 or (p.returncode in (1, 3) and bool(p.stderr.strip()))
            except subprocess.TimeoutExpired:
                codigo, limpo = 'tempo', False
                fonte.write_bytes(texto + SONDA)
                try:
                    p = subprocess.run([*interp, str(fonte)], stdin=subprocess.DEVNULL, capture_output=True, timeout=o.tempo, cwd=caso)
                    if p.returncode == 1 and 'a função declara -> inteiro'.encode() in p.stderr:
                        codigo = 'tempo na execução'
                except subprocess.TimeoutExpired:
                    pass
            dif = []
            if not limpo:
                dif = [l for l in difflib.unified_diff(original.decode('utf-8', 'replace').split('\n'),
                       texto.decode('utf-8', 'replace').split('\n'), n=0, lineterm='') if l[:3] not in ('---', '+++') and l[:2] != '@@']
                destino = LAB / 'relatorio' / 'mutacoes'
                destino.mkdir(parents=True, exist_ok=True)
                (destino / f'{o.semente}_{k}.enlace').write_bytes(texto)
            return k, codigo, limpo, dif

        with concurrent.futures.ThreadPoolExecutor(o.processos) as ex:
            r = list(ex.map(executar, range(parte - 1, o.n, partes)))
    contagem = collections.Counter(str(c) for _, c, _, _ in r)
    print(f'{len(r)} mutações de {len(fontes)} programas, semente {o.semente}, parte {o.parte}: '
          + ', '.join(f'código {c}: {n}' if c[:5] != 'tempo' else f'{c}: {n}' for c, n in sorted(contagem.items())))
    ruins = [(k, c, dif) for k, c, limpo, dif in r if not limpo]
    for k, c, dif in ruins:
        print(f'ANALISAR {o.semente}_{k}: {c}', *(f'    {l[:150]}' for l in dif[:8]), sep='\n')
    return 1 if ruins else 0


if __name__ == '__main__':
    sys.exit(main())
