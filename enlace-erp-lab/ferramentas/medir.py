"""Mede tempo e memória dos programas de desempenho/, um de cada vez.

Uso: python medir.py INTERPRETADOR [-n MEDIDAS] [--so TRECHO] [--comparar RELATORIO.json]

Cada programa roda uma vez sem contar, para os arquivos já estarem em memória, e depois MEDIDAS vezes (padrão 3).
Não há meta de tempo: só um resultado errado reprova. Linhas "ms NOME: N" que o programa imprime viram fases.
D02 (checagem de tipos) e D03 (módulos) são gerados aqui, porque seriam arquivos enormes.
"""
import argparse, json, pathlib, platform, re, statistics, sys, tempfile
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from validar import LAB, executar

ESPERADO = {
    'D01': 'ok', 'D02': '1', 'D03': '19900', 'D04': '1000 112 1000', 'D05': '10000 1112 10000', 'D06': '100000 11112 100000',
    'D07': '1000000 499999500000', 'D08': '0 299999 t100000 t199999', 'D09': 'Saldo: R$ 250,00 verdadeiro',
    'D10': 'Ok(0) 10500', 'D11': '75025', 'D12': 'Ok(0) 2000', 'D13': '499999500000', 'D14': '16777216 18874368 falso',
    'D15': '524289 verdadeiro', 'D16': 'verdadeiro 100000', 'D17': '300000', 'D18': '200000', 'D19': '200000', 'D20': '12497500',
    'D21': 'Ok(980) Ok(1000)', 'D22': '1000000'}


def gerar(pasta):
    funcoes = ''.join(f'func f{i}(a: inteiro, b: texto) -> inteiro:\n    var x := a + {i}\n    se x > 10:\n'
                      f'        retornar x\n    retornar tamanho(b) + x\n' for i in range(5000))
    (pasta / 'D02_checagem.enlace').write_text(
        '// mede: checagem de 5.000 funções (30 mil linhas) que não são chamadas\n' + funcoes + 'func principal():\n    imprimir(1)\n', encoding='utf-8')
    linhas = ['// mede: 200 módulos importados lado a lado']
    for i in range(200):
        (pasta / f'm{i}.enlace').write_text(f'func v() -> inteiro:\n    retornar {i}\n', encoding='utf-8')
        linhas.append(f'importar "m{i}.enlace" como m{i}')
    linhas += ['func principal():', '    imprimir(' + ' + '.join(f'm{i}.v()' for i in range(200)) + ')']
    (pasta / 'D03_modulos.enlace').write_text('\n'.join(linhas) + '\n', encoding='utf-8')
    return [pasta / 'D02_checagem.enlace', pasta / 'D03_modulos.enlace']


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    a = argparse.ArgumentParser()
    a.add_argument('interpretador')
    a.add_argument('-n', type=int, default=3)
    a.add_argument('--so', default='')
    a.add_argument('--comparar')
    o = a.parse_args()
    interp = str(pathlib.Path(o.interpretador).resolve())
    antes = {r['id']: r for r in json.loads(pathlib.Path(o.comparar).read_text(encoding='utf-8'))} if o.comparar else {}
    resultados, errados = [], 0
    with tempfile.TemporaryDirectory() as t:
        gerados = pathlib.Path(t, 'fontes'); gerados.mkdir()
        trabalho = pathlib.Path(t, 'trabalho'); trabalho.mkdir()
        programas = sorted([*(LAB / 'desempenho').glob('D*.enlace'), *gerar(gerados)], key=lambda p: p.name)
        print(f'{platform.platform()}, {o.n} medidas por programa, mediana (menor a maior)\n')
        print('| Programa | O que mede | Tempo (ms) | Pico (MB) |' + (' Antes (ms) |' if antes else ''))
        print('|---|---|---|---|' + ('---|' if antes else ''))
        for p in (p for p in programas if o.so in p.name):
            medidas = [executar([interp, str(p)], str(trabalho), 300) for _ in range(o.n + 1)][1:]
            medidas = [(c, s.decode('utf-8', 'replace').replace('\r', ''), e.decode('utf-8', 'replace'), *resto) for c, s, e, *resto in medidas]
            saida = medidas[-1][1]
            fases = {n: statistics.median(int(x) for m in medidas for x in re.findall(rf'^ms {re.escape(n)}: (\d+)', m[1], re.M))
                     for n in re.findall(r'^ms (.+): \d+', saida, re.M)}
            certo = all(m[0] == 0 and re.sub(r'^ms .*\n?', '', m[1], flags=re.M).strip() == ESPERADO[p.name[:3]] for m in medidas)
            errados += not certo
            ms = [round(m[3] * 1000) for m in medidas]
            r = {'id': p.stem, 'ms': statistics.median(ms), 'menor': min(ms), 'maior': max(ms), 'pico_mb': round(max(m[4] for m in medidas), 1), 'fases': fases, 'certo': certo}
            resultados.append(r)
            mede = p.read_text(encoding='utf-8').split('\n')[0].replace('// mede: ', '')
            print(f"| {p.stem} | {mede}{'' if certo else ' **RESULTADO ERRADO**'} | {r['ms']:.0f} ({r['menor']} a {r['maior']}) | {r['pico_mb']} |"
                  + (f" {antes[p.stem]['ms']:.0f} |" if p.stem in antes else ''), flush=True)
            for n, v in fases.items():
                print(f'| | {n} | {v:.0f} | |' + (' |' if antes else ''))
            if not certo:
                print(saida[-300:], medidas[-1][2][-300:], file=sys.stderr)
    destino = LAB / 'relatorio'
    destino.mkdir(exist_ok=True)
    (destino / 'desempenho.json').write_text(json.dumps(resultados, ensure_ascii=False, indent=1), encoding='utf-8')
    return 1 if errados else 0


if __name__ == '__main__':
    sys.exit(main())
