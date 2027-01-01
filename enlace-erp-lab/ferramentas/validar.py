"""Executa os testes do Enlace ERP Lab e gera o relatório.

    python validar.py CAMINHO_DO_ENLACE [-n REPETIÇÕES] [--so TRECHO] [--autoteste]

Cada teste é um programa .enlace com um .txt ao lado: saída, '--- erros', erros e '--- codigo N'.
Pastas começadas por '_' guardam módulos de apoio. O cabeçalho do programa aceita:

    // recurso: o que é exercitado          (obrigatório)
    // esperado: de onde vem o valor        (obrigatório)
    // sistemas: linux, macos, windows      (só roda nesses)
    // memoria: MB                          (roda com N e 8N; N é a constante marcada com // VOLTAS)
    // limitacao: ID                        (registra o comportamento de hoje; não conta como aprovado)
    // defeito: ID                          (exige o comportamento certo; enquanto falhar, é defeito confirmado)
    // tempo: segundos                      (padrão 30)
    // limites: --memoria MB --ler PASTA    (opções do interpretador; <LAB> é a pasta do laboratório)
    // acesso: livre                        (usa arquivos fora da pasta do teste: não recebe permissões)

Com mais de uma repetição, as pares rodam com limites folgados e permissão só para o que os testes usam, que não podem mudar nada (menos nos testes de memória e
nos que já têm limites).
"""
import argparse, collections, ctypes, datetime, json, os, pathlib, platform, re, shlex, shutil, signal, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

LAB = pathlib.Path(__file__).resolve().parent.parent
SISTEMA = {"Windows": "windows", "Linux": "linux", "Darwin": "macos"}.get(platform.system(), platform.system().lower())
if os.name == "nt":
    SISTEMA = "windows"

    class Contadores(ctypes.Structure):
        _fields_ = [("cb", ctypes.c_ulong), ("falhas", ctypes.c_ulong)] + [
            (n, ctypes.c_size_t) for n in ("pico", "atual", "a", "b", "c", "d", "pagina", "pico_pagina")]


# No Linux, o pico que o sistema informa inclui a memória do Python que iniciou o programa. Iniciado pelo time, que é
# pequeno, o pico é só do programa.
TIME = "/usr/bin/time" if SISTEMA == "linux" and os.access("/usr/bin/time", os.X_OK) else None


FOLGADOS = ["--memoria", "4000", "--tempo", "900"]
SO_O_USADO = ["--ler", ".", "--gravar", ".", "--ler", str(LAB)]


def executar(comando, pasta, limite, ambiente=None, medir=False, entrada=""):
    """Devolve (código ou 'tempo', saída, erros, segundos, pico de memória em MB)."""
    inicio = time.perf_counter()
    with tempfile.TemporaryFile() as fs, tempfile.TemporaryFile() as fe, tempfile.TemporaryFile() as fi:
        fi.write(entrada.encode()); fi.seek(0)
        medida = pathlib.Path(f"{pasta}.pico") if medir and TIME else None
        if medida:
            comando = [TIME, "-f", "%M", "-o", str(medida), *comando]
        p = subprocess.Popen(comando, stdin=fi, stdout=fs, stderr=fe, cwd=pasta, env=ambiente,
                             start_new_session=bool(medida))
        pico = 0.0
        if os.name == "nt":
            try:
                codigo = p.wait(limite)
            except subprocess.TimeoutExpired:
                p.kill(); p.wait(); codigo = "tempo"
            c = Contadores(); c.cb = ctypes.sizeof(c)
            f = ctypes.windll.psapi.GetProcessMemoryInfo
            f.argtypes = [ctypes.c_void_p, ctypes.POINTER(Contadores), ctypes.c_ulong]
            if f(int(p._handle), ctypes.byref(c), c.cb):
                pico = c.pico / 1048576
        else:
            codigo = None
            while codigo is None:
                pid, estado, uso = os.wait4(p.pid, os.WNOHANG)
                if pid:
                    codigo = os.waitstatus_to_exitcode(estado)
                    pico = uso.ru_maxrss / (1048576 if SISTEMA == "macos" else 1024)
                elif time.perf_counter() - inicio > limite:
                    os.killpg(p.pid, signal.SIGKILL) if medida else p.kill(); os.wait4(p.pid, 0); codigo = "tempo"
                else:
                    time.sleep(0.002)
            p.returncode = 0
            if medida:
                if codigo != "tempo":
                    pico = int(medida.read_text().split()[-1]) / 1024
                medida.unlink(missing_ok=True)
        gasto = time.perf_counter() - inicio
        fs.seek(0); fe.seek(0)
        return codigo, fs.read(), fe.read(), gasto, pico


def texto(b, raiz):
    s = b.decode("utf-8", "backslashreplace").replace("\r\n", "\n")
    for r in {str(raiz), str(raiz).replace("\\", "/")}:
        s = s.replace(r, "<TESTES>")
    for r in {str(LAB), str(LAB).replace("\\", "/")}:
        s = s.replace(r, "<LAB>")
    return s.rstrip("\n")


def montar(codigo, saida, erros):
    return f"{saida}\n--- erros\n{erros}\n--- codigo {codigo}"


def cabecalho(fonte):
    h = {}
    for linha in fonte.splitlines():
        m = re.match(r"// (recurso|esperado|sistemas|memoria|limitacao|defeito|tempo|limites|acesso|argumentos|entrada): (.+)", linha)
        if m:
            h[m[1]] = m[2].strip()
        elif not linha.startswith("//"):
            break
    return h


def testar(arq, raiz, binario, repeticoes):
    r = {"id": arq.relative_to(raiz).with_suffix("").as_posix(), "falhas": 0, "execucoes": 0, "segundos": 0.0, "pico_mb": 0.0}
    fonte = arq.read_bytes().decode("utf-8", "replace").lstrip("\ufeff").replace("\r\n", "\n")
    h = cabecalho(fonte)
    r.update(recurso=h.get("recurso", ""), origem=h.get("esperado", ""))

    def fim(situacao, motivo=""):
        if "defeito" in h and situacao in ("reprovado", "aprovado"):
            motivo = h["defeito"] + (": " + motivo if motivo else ": já corrigido, retire a marca")
            situacao = "defeito confirmado" if situacao == "reprovado" else "defeito corrigido"
        r.update(situacao=situacao, motivo=motivo)
        return r
    gabarito = arq.with_suffix(".txt")
    if not gabarito.exists():
        return fim("reprovado", "sem resultado esperado")
    if "recurso" not in h or "esperado" not in h:
        return fim("reprovado", "cabeçalho incompleto")
    quer = gabarito.read_text(encoding="utf-8").replace("\r\n", "\n").rstrip("\n")
    m = re.search(r"\n--- erros\n(.*)\n--- codigo (\d+)$", "\n" + quer, re.S)
    if not m:
        return fim("reprovado", "resultado esperado fora do formato")
    recusado = "erro(s) de tipo" in m[1]
    if recusado and 'imprimir("MARCADOR")' not in fonte:
        return fim("reprovado", "programa com erro de tipo sem MARCADOR")
    if "sistemas" in h and SISTEMA not in re.split(r"[,\s]+", h["sistemas"]):
        return fim("ignorado", "só em " + h["sistemas"])
    limite = float(h.get("tempo", 30))
    ambiente = None
    if "memoria" in h:   # o AddressSanitizer guarda a memória liberada, o que pareceria vazamento
        ambiente = dict(os.environ, ASAN_OPTIONS=os.environ.get("ASAN_OPTIONS", "") + ":quarantine_size_mb=0:thread_local_quarantine_size_kb=0")
    pasta = pathlib.Path(tempfile.mkdtemp(prefix="erplab_"))
    try:
        opcoes = [o.replace("<LAB>", str(LAB)) for o in h.get("limites", "").split()]
        folgados = FOLGADOS + SO_O_USADO * (h.get("acesso") != "livre")
        for volta in range(repeticoes):
            for sobra in list(pasta.iterdir()):   # cada repetição começa sem arquivos da anterior
                shutil.rmtree(sobra) if sobra.is_dir() else sobra.unlink()
            codigo, s, e, gasto, pico = executar(
                [binario, *(folgados if volta % 2 and not opcoes and "memoria" not in h else opcoes), arq.as_posix(), *(a.replace("<LAB>", LAB.as_posix()) for a in shlex.split(h.get("argumentos", "")))],
                pasta, limite, ambiente, "memoria" in h, h.get("entrada", "").replace("\\n", "\n").replace("\\t", "\t").replace("\\r", "\r"))
            obtido = montar(codigo, texto(s, raiz), texto(e, raiz))
            r["execucoes"] += 1; r["segundos"] = max(r["segundos"], gasto); r["pico_mb"] = max(r["pico_mb"], pico)
            if obtido != quer or (recusado and b"MARCADOR" in s):
                r["falhas"] += 1; r["obtido"] = obtido
        if r["falhas"]:
            r["quer"] = quer; r["fonte"] = fonte
            motivo = f"{r['falhas']} de {repeticoes} execuções diferentes do esperado"
            return fim("limitação mudou" if "limitacao" in h else "reprovado", motivo)
        if "memoria" in h:
            marca = re.search(r"(\d+)([^\d\n]*// VOLTAS)", fonte)
            if not marca:
                return fim("reprovado", "teste de memória sem // VOLTAS")
            maior = pasta / "maior.enlace"

            def com_voltas(vezes):
                copia = fonte[:marca.start()] + str(vezes * int(marca[1])) + fonte[marca.end(1):]
                # a cópia fica em outra pasta, e 'importar' parte da pasta do arquivo
                copia = re.sub(r'^importar "([^"]+)"', lambda m: f'importar "{(arq.parent / m[1]).resolve().as_posix()}"', copia, flags=re.M)
                maior.write_text(copia, encoding="utf-8")
                codigo, _, e, _, pico = executar([binario, *opcoes, maior.as_posix()], pasta, limite * vezes, ambiente, True)
                return codigo, e, pico
            codigo, e, pico8 = com_voltas(8)
            cresceu = pico8 - r["pico_mb"]
            r["pico_8n_mb"] = pico8
            # o AddressSanitizer guarda cerca de 200 bytes por tarefa criada e reservas que crescem até uns 4 MB e param
            folga = 0 if "limitacao" in h else float(os.environ.get("ERPLAB_FOLGA_MB", 0))
            permitido = float(h["memoria"]) + folga
            if codigo == 0 and cresceu > permitido and "limitacao" not in h:
                # o sistema às vezes reserva um pouco mais, uma vez só. Um vazamento cresce de novo, e mais, de 8N para 16N
                codigo, e, pico16 = com_voltas(16)
                if codigo == 0 and pico16 - pico8 <= permitido:
                    cresceu = 0
            if codigo != 0 or cresceu > permitido:
                return fim("limitação conhecida" if "limitacao" in h and codigo == 0 else "reprovado",
                           f"memória cresceu {cresceu:.1f} MB de N para 8N (código {codigo}{" " + texto(e, raiz) if e else ""})")
            if "limitacao" in h:
                return fim("limitação mudou", "a memória não cresce mais")
        return fim("limitação conhecida" if "limitacao" in h else "aprovado", h.get("limitacao", ""))
    finally:
        shutil.rmtree(pasta, ignore_errors=True)


def rodar(raiz, binario, repeticoes, so="", processos=None):
    arqs = [a for a in sorted(raiz.rglob("*.enlace"))
            if not any(p.startswith("_") for p in a.relative_to(raiz).parts) and so in a.relative_to(raiz).as_posix()]
    processos = processos or max(2, (os.cpu_count() or 4) * 3 // 4)
    with ThreadPoolExecutor(processos) as ex:
        return list(ex.map(lambda a: testar(a, raiz, binario, repeticoes), arqs))


def linha_de(*comando):
    try:
        return subprocess.run(comando, capture_output=True, cwd=LAB).stdout.decode("utf-8", "replace").strip().split("\n")[0]
    except OSError:
        return "não disponível"


def relatorio(rs, binario, repeticoes, gasto):
    cont = collections.Counter(r["situacao"] for r in rs)
    cat = collections.defaultdict(collections.Counter)
    for r in rs:
        cat[r["id"].rsplit("/", 1)[0]][r["situacao"]] += 1
    o = ["# Relatório de execução", "", "| Item | Valor |", "|---|---|",
         f"| Data | {datetime.datetime.now():%d/%m/%Y %H:%M} |", f"| Versão | {linha_de(binario, '--versao')} |",
         f"| Commit | {linha_de('git', 'rev-parse', 'HEAD')} |",
         f"| Compilador | {os.environ.get('ERPLAB_COMPILADOR', 'não informado')} |",
         f"| Sistema | {platform.platform()} {platform.machine()} |", f"| Repetições | {repeticoes} |",
         f"| Execuções | {sum(r['execucoes'] for r in rs)} |", f"| Duração | {gasto:.0f} s |", "",
         "| Situação | Testes |", "|---|---|"] + [f"| {k} | {v} |" for k, v in sorted(cont.items())]
    o += ["", "| Categoria | Aprovados | Reprovados | Defeitos | Ignorados | Limitações |", "|---|---|---|---|---|---|"]
    for c, k in sorted(cat.items()):
        o.append(f"| {c} | {k['aprovado']} | {k['reprovado']} | {k['defeito confirmado']} | {k['ignorado']} | {k['limitação conhecida'] + k['limitação mudou']} |")
    for titulo, sit in (("Reprovados", "reprovado"), ("Defeitos confirmados", "defeito confirmado"),
                        ("Defeitos corrigidos", "defeito corrigido"), ("Limitações que mudaram", "limitação mudou"),
                        ("Ignorados", "ignorado"), ("Limitações conhecidas", "limitação conhecida")):
        lista = [r for r in rs if r["situacao"] == sit]
        if lista:
            o += ["", f"## {titulo}", ""] + [f"- `{r['id']}`: {r['recurso']} ({r['motivo']})" for r in lista]
    for r in rs:
        if "obtido" in r:
            o += ["", f"## Detalhe de `{r['id']}`", "", "Programa:", "```text", r["fonte"].rstrip(), "```",
                  "Esperado:", "```text", r["quer"], "```", "Obtido:", "```text", r["obtido"], "```"]
    o += ["", "## Todos os testes", "", "| Teste | Recurso | Situação | Maior tempo (ms) | Pico (MB) |", "|---|---|---|---|---|"]
    o += [f"| {r['id']} | {r['recurso'].replace('|', '/')} | {r['situacao']} | {r['segundos'] * 1000:.0f} | {r['pico_mb']:.1f} |" for r in rs]
    d = LAB / "relatorio"; d.mkdir(exist_ok=True)
    (d / "relatorio.md").write_text("\n".join(o) + "\n", encoding="utf-8")
    (d / "relatorio.json").write_text(json.dumps(rs, ensure_ascii=False, indent=1), encoding="utf-8")
    return cont


def autoteste(binario):
    """O executor precisa reconhecer cada tipo de falha; senão, 'aprovado' não quer dizer nada."""
    c = "// recurso: x\n// esperado: x\n"
    p = "func principal():\n"
    ok = "\n--- erros\n\n--- codigo 0"
    tipo = "1 erro(s) de tipo -- o programa não foi executado:\n  linha 5: variável não definida: 'x'"
    cresce = c + "// memoria: 1\n" + p + "    var l := []\n    var i := 0\n    enquanto i < 100000: // VOLTAS\n        adicionar(l, [i])\n        i = i + 1\n"
    casos = {
        "certo": (c + p + "    imprimir(1)\n", "1" + ok, "aprovado"),
        "saida_errada": (c + p + "    imprimir(2)\n", "1" + ok, "reprovado"),
        "codigo_errado": (c + p + "    imprimir(1)\n", "1\n--- erros\n\n--- codigo 1", "reprovado"),
        "erro_errado": (c + p + "    imprimir(1 / 0)\n", "\n--- erros\nerro: linha 4: outro\n--- codigo 1", "reprovado"),
        "laco": (c + "// tempo: 1\n" + p + "    enquanto verdadeiro:\n        ceder\n", ok, "reprovado"),
        "limite_certo": (c + "// limites: --tempo 1\n" + p + "    enquanto verdadeiro: ceder\n", "\n--- erros\nerro: linha 5: o programa passou do limite de 1 segundo\n--- codigo 3", "aprovado"),
        "limite_sem_efeito": (c + "// limites: --tempo 5\n" + p + "    imprimir(1)\n", "1\n--- erros\n\n--- codigo 3", "reprovado"),
        "marcador_ausente": (c + p + "    imprimir(1)\n    imprimir(x)\n", "\n--- erros\n" + tipo + "\n--- codigo 1", "reprovado"),
        "marcador_certo": (c + p + '    imprimir("MARCADOR")\n    imprimir(x)\n', "\n--- erros\n" + tipo + "\n--- codigo 1", "aprovado"),
        "marcador_executado": (c + p + '    imprimir("MARCADOR")\n', "MARCADOR\n--- erros\n1 erro(s) de tipo\n--- codigo 0", "reprovado"),
        "memoria_cresce": (cresce, ok, "reprovado"),
        "memoria_estavel": (cresce.replace("adicionar(l, [i])", "l = [i]"), ok, "aprovado"),
        "memoria_com_modulo": (cresce.replace(p, 'importar "_mod/m.enlace" como m\n' + p).replace("adicionar(l, [i])", "l = m.par(i)"), ok, "aprovado"),
        "limitacao": (c + "// limitacao: M0\n" + p + "    imprimir(1)\n", "1" + ok, "limitação conhecida"),
        "limitacao_mudou": (c + "// limitacao: M0\n" + p + "    imprimir(2)\n", "1" + ok, "limitação mudou"),
        "defeito": (c + "// defeito: P0\n" + p + "    imprimir(2)\n", "1" + ok, "defeito confirmado"),
        "defeito_corrigido": (c + "// defeito: P0\n" + p + "    imprimir(1)\n", "1" + ok, "defeito corrigido"),
        "outro_sistema": (c + "// sistemas: nenhum\n" + p + "    imprimir(1)\n", "1" + ok, "ignorado"),
        "sem_gabarito": (c + p + "    imprimir(1)\n", None, "reprovado"),
        "sem_cabecalho": (p + "    imprimir(1)\n", "1" + ok, "reprovado"),
    }
    with tempfile.TemporaryDirectory() as d:
        raiz = pathlib.Path(d).resolve()
        (raiz / "_mod").mkdir()
        (raiz / "_mod/m.enlace").write_text("func par(i: inteiro) -> Lista<inteiro>:\n    retornar [i, i]\n", encoding="utf-8")
        for nome, (fonte, quer, _) in casos.items():
            (raiz / f"{nome}.enlace").write_text(fonte, encoding="utf-8")
            if quer is not None:
                (raiz / f"{nome}.txt").write_text(quer + "\n", encoding="utf-8")
        motivos = {"memoria_cresce": "memória cresceu", "sem_gabarito": "sem resultado", "sem_cabecalho": "cabeçalho",
                   "marcador_ausente": "sem MARCADOR"}
        errados = [(r["id"], r["situacao"], r["motivo"]) for r in rodar(raiz, binario, 1)
                   if r["situacao"] != casos[r["id"]][2] or motivos.get(r["id"], "") not in r["motivo"]
                   or (r["id"] == "laco" and "--- codigo tempo" not in r["obtido"])]
    for e in errados:
        print("AUTOTESTE FALHOU", *e)
    print(f"Autoteste do executor: {len(casos) - len(errados)} de {len(casos)}.")
    return not errados


def main():
    a = argparse.ArgumentParser()
    a.add_argument("binario"); a.add_argument("-n", type=int, default=1); a.add_argument("--so", default="")
    a.add_argument("--autoteste", action="store_true"); a.add_argument("--processos", type=int)
    a = a.parse_args()
    for s in (sys.stdout, sys.stderr):
        s.reconfigure(encoding="utf-8")
    binario = str(pathlib.Path(a.binario).resolve())
    if a.autoteste:
        sys.exit(0 if autoteste(binario) else 1)
    inicio = time.perf_counter()
    rs = rodar(LAB / "testes", binario, a.n, a.so, a.processos)
    if SISTEMA == "linux" and not TIME:
        print("AVISO: sem /usr/bin/time, a memória medida inclui a do Python e pode esconder um vazamento pequeno")
    cont = relatorio(rs, binario, a.n, time.perf_counter() - inicio)
    for r in rs:
        if r["situacao"] in ("reprovado", "limitação mudou", "defeito confirmado", "defeito corrigido"):
            print(f"{r['situacao'].upper()} {r['id']}: {r['motivo']}")
    print(", ".join(f"{k}: {v}" for k, v in sorted(cont.items())), f"({a.n} repetição(ões), {time.perf_counter() - inicio:.0f} s)")
    sys.exit(1 if not rs or cont["reprovado"] or cont["limitação mudou"] or cont["defeito corrigido"] else 0)


if __name__ == "__main__":
    main()
