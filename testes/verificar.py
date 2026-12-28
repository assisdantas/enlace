#!/usr/bin/env python3
"""Confere 'enlace --verificar': os mesmos erros da execução, no arquivo e na linha certos, e nunca executar.

Uso: python testes/verificar.py [caminho/do/enlace]      Usa só a biblioteca padrão.
"""
import json, os, random, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
enlace = Path(sys.argv[1] if len(sys.argv) > 1 else RAIZ / 'enlace')
if os.name == 'nt' and enlace.suffix != '.exe':
    enlace = enlace.with_name(enlace.name + '.exe')
enlace = str(enlace.resolve())
sys.stdout.reconfigure(encoding='utf-8')
falhas = []


def rodar(*argumentos, pasta=RAIZ):
    r = subprocess.run([enlace, *map(str, argumentos)], cwd=pasta, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
    return r.returncode, r.stdout.replace(b'\r\n', b'\n'), r.stderr.replace(b'\r\n', b'\n')


def conferir(nome, certo, detalhe=''):
    if not certo:
        falhas.append(f'{nome}: {detalhe}')


def em_json(nome, *argumentos, pasta=RAIZ):
    """Roda com --formato json e confere o contrato. Devolve (código, documento)."""
    codigo, saida, erros = rodar('--verificar', '--formato', 'json', *argumentos, pasta=pasta)
    try:
        doc = json.loads(saida.decode('utf-8'))
        assert doc['formato'] == 1 and codigo == (1 if doc['diagnosticos'] else 0) and not erros
        for d in doc['diagnosticos']:
            assert re.fullmatch(r'E[1-6]\d{3}', d['codigo']) and d['severidade'] == 'erro' and d['linha'] >= 1 and d['mensagem']
            assert 0 <= d['arquivo'] < len(doc['arquivos'])
        return codigo, doc
    except (ValueError, KeyError, AssertionError) as e:
        falhas.append(f'{nome}: código {codigo}, {type(e).__name__} {e}\n{saida[:500]}\n{erros[:500]}')
        return codigo, None


# ---------- os mesmos erros da execução, em todos os programas do repositório ----------

def comparar(arquivo):
    nome = arquivo.relative_to(RAIZ).as_posix()
    codigo, doc = em_json(nome, nome)
    if not doc:
        return
    achados = sorted((f"{doc['arquivos'][d['arquivo']]}, " if d['arquivo'] else '') + f"linha {d['linha']}: {d['mensagem']}" for d in doc['diagnosticos'])
    textos = [t.decode('utf-8', 'replace') for t in rodar('--verificar', nome)[2].splitlines()]
    conferir(nome, len(textos) == (len(achados) + 1 if achados else 0), 'a saída em texto tem outra quantidade de erros')
    if not achados:   # aprovado: a execução não pode ter sido recusada antes de começar
        for guardado in (RAIZ / 'testes/esperado' / (arquivo.stem + '.txt'), arquivo.with_suffix('.txt')):
            if guardado.exists():
                conferir(nome, 'erro(s) de tipo' not in guardado.read_text(encoding='utf-8'), 'a execução recusa, e --verificar aprova')
        return
    if [d['codigo'] for d in doc['diagnosticos']] == ['E6005']:   # sem 'principal': a execução não informa a linha
        return
    # com erro, o programa não chega a executar; por isso é seguro rodá-lo aqui
    codigo, saida, erros = rodar(nome)
    erros = erros.decode('utf-8', 'replace')
    executados = sorted(set(re.findall(r'^(?:  |erro: )((?:\S.*, )?linha \d+: .*(?:\n(?!  (?:\S.*, )?linha \d|erro: ).+)*)$', erros, re.M)))
    conferir(nome, codigo == 1 and not saida and executados == sorted(set(achados)),
             f'erros diferentes\n--- execução\n{erros}\n--- verificar\n' + '\n'.join(achados))


programas = [p for pasta in ('examples', 'testes/casos', 'enlace-erp-lab') for p in sorted((RAIZ / pasta).rglob('*.enlace'))
             if b'\0' not in p.read_bytes() and re.search(r'^func(?:ao|ão)? +principal\b', p.read_text(encoding='utf-8', errors='replace'), re.M)]
with ThreadPoolExecutor(min(8, os.cpu_count() or 2)) as grupo:
    list(grupo.map(comparar, programas))

with tempfile.TemporaryDirectory() as temp:
    temp = Path(temp)

    def gravar(nome, texto):
        (temp / nome).parent.mkdir(exist_ok=True, parents=True)
        (temp / nome).write_bytes(texto if isinstance(texto, bytes) else texto.encode('utf-8'))
        return nome

    # nunca executar
    gravar('grava.enlace', 'func principal():\n    escrever_arquivo_texto("prova.txt", "x")\n')
    for formato in ([], ['--formato', 'json']):
        codigo = rodar('--verificar', *formato, 'grava.enlace', pasta=temp)[0]
        conferir('nunca executar', codigo == 0 and not (temp / 'prova.txt').exists(), f'código {codigo}, ou o programa foi executado')

    # o arquivo certo, também dentro de um módulo; um módulo importado duas vezes não repete o erro
    gravar('partes/base.enlace', 'func dobro(n: inteiro) -> inteiro:\n    retornar m\n')
    gravar('partes/meio.enlace', 'importar "base.enlace" como b\nfunc f() -> inteiro:\n    retornar b.dobro("x")\n')
    gravar('a.enlace', 'importar "partes/base.enlace" como b\nimportar "partes/meio.enlace" como m\nfunc principal():\n    imprimir(y)\n')
    doc = em_json('arquivo certo', 'a.enlace', pasta=temp)[1] or {'diagnosticos': [], 'arquivos': []}
    onde = [(doc['arquivos'][d['arquivo']], d['linha'], d['codigo']) for d in doc['diagnosticos']]
    conferir('arquivo certo', onde == [('a.enlace', 4, 'E3006'), ('partes/base.enlace', 2, 'E3006'), ('partes/meio.enlace', 3, 'E5002')], onde)
    codigo, _, erros = rodar('--verificar', 'a.enlace', pasta=temp)
    conferir('texto', codigo == 1 and "a.enlace:4: E3006: variável não definida: 'y'\n" in erros.decode('utf-8') and erros.endswith(b'3 erro(s) encontrado(s).\n'), erros)
    gravar('partes/quebrado.enlace', 'func f():\n    var x :=\n')
    gravar('b.enlace', '\nimportar "partes/quebrado.enlace" como q\nfunc principal():\n    q.f()\n')
    doc = em_json('sintaxe no módulo', 'b.enlace', pasta=temp)[1] or {'diagnosticos': [], 'arquivos': []}
    conferir('sintaxe no módulo', [(doc['arquivos'][d['arquivo']], d['linha']) for d in doc['diagnosticos']] == [('partes/quebrado.enlace', 2)], doc)

    # vários erros de escrita de uma vez, no programa e nos módulos, sem inventar erros que são só consequência
    gravar('d.enlace', 'importar "partes/quebrado.enlace" como q\nimportar "partes/sumiu.enlace" como s\nfunc f(v: s.T):\n    var x := (1\n    se x\n        imprimir(1))\n    senao:\n        imprimir(2)\nfunc principal():\n    q.f()\n')
    doc = em_json('vários de escrita', 'd.enlace', pasta=temp)[1] or {'diagnosticos': [], 'arquivos': []}
    conferir('vários de escrita', [(d['arquivo'], d['linha'], d['codigo']) for d in doc['diagnosticos']]
             == [(0, 2, 'E6002'), (0, 4, 'E2002'), (0, 5, 'E2002'), (0, 6, 'E2002'), (1, 2, 'E2005')], doc)
    for nome, conteudo, codigo_erro in (('nao_existe', None, 'E6002'), ('binario', b'func f():\n\0', 'E6004')):
        if conteudo:
            gravar(f'partes/{nome}.enlace', conteudo)
        gravar('c.enlace', f'\n\nimportar "partes/{nome}.enlace" como q\nfunc principal():\n    imprimir(1)\n')
        doc = em_json(nome, 'c.enlace', pasta=temp)[1] or {'diagnosticos': []}
        conferir(nome, [(d['codigo'], d['arquivo'], d['linha']) for d in doc['diagnosticos']] == [(codigo_erro, 0, 3)], doc)

    # sem 'principal', só com --biblioteca
    doc = em_json('sem principal', 'partes/base.enlace', pasta=temp)[1] or {'diagnosticos': []}
    conferir('sem principal', [d['codigo'] for d in doc['diagnosticos']] == ['E6005', 'E3006'], doc)
    doc = em_json('biblioteca', '--biblioteca', 'partes/base.enlace', pasta=temp)[1] or {'diagnosticos': []}
    conferir('biblioteca', [d['codigo'] for d in doc['diagnosticos']] == ['E3006'], doc)

    # nome com acento e aspas na mensagem continuam em JSON válido; arquivo fora de UTF-8 é recusado
    gravar('ação.enlace', 'func principal():\n    imprimir("a" + 1, "x\\\\y")\n')
    doc = em_json('acento', 'ação.enlace', pasta=temp)[1] or {'arquivos': []}
    conferir('acento', doc['arquivos'] == ['ação.enlace'], doc)
    gravar('latin1.enlace', 'func principal():\n    imprimir(pre\xe7o)\n'.encode('latin-1'))
    doc = em_json('fora de UTF-8', 'latin1.enlace', pasta=temp)[1] or {'diagnosticos': []}
    conferir('fora de UTF-8', [(d['codigo'], d['linha']) for d in doc['diagnosticos']] == [('E1011', 2)], doc)

    # uso incorreto ou arquivo inacessível: código 2 e nada na saída, para não ser confundido com erro no programa
    for argumentos in ([], ['--formato', 'json'], ['--formato', 'xml', 'a.enlace'], ['--outra', 'a.enlace'], ['a.enlace', 'b.enlace'],
                       ['a.enlace', '--formato'], ['nao_existe.enlace'], ['--formato', 'json', 'nao_existe.enlace'], ['partes/binario.enlace']):
        codigo, saida, erros = rodar('--verificar', *argumentos, pasta=temp)
        conferir(f'uso {argumentos}', codigo == 2 and not saida and erros, f'código {codigo}, saída {saida}')

    # programas corrompidos: sempre uma resposta válida, sem queda
    sorteio = random.Random(8)
    bases = [p.read_bytes() for p in sorted((RAIZ / 'examples').glob('*.enlace'))]
    pedacos = [b'"', b'{', b'}', b'(', b')', b'[', b'\n', b'    ', b':', b'\xff', b'\\', b'...', b'9' * 30, b'importar', b'caso', b'?', b'->']

    def corromper(i):
        return bytes_mudados[i] and em_json(f'corrompido {i}', '--biblioteca', gravar(f'z{i}.enlace', bytes_mudados[i]), pasta=temp)

    bytes_mudados = []
    for _ in range(400):
        b = sorteio.choice(bases)
        for _ in range(sorteio.randint(1, 4)):
            i, j = sorted(sorteio.randrange(len(b) + 1) for _ in range(2))
            b = sorteio.choice((b[:i], b[:i] + sorteio.choice(pedacos) + b[i:], b[:i] + b[min(j, i + 20):]))
            b = b or b' '
        bytes_mudados.append(b)
    with ThreadPoolExecutor(min(8, os.cpu_count() or 2)) as grupo:
        list(grupo.map(corromper, range(len(bytes_mudados))))

for f in falhas:
    print('FALHOU', f)
if falhas:
    sys.exit(1)
print(f'Conferência certa: {len(programas)} programas comparados com a execução e {len(bytes_mudados)} corrompidos.')
