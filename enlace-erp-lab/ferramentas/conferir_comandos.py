"""Usa o ERP para conferir os comandos do Enlace que não executam o programa e a saída entregue na hora.

    python conferir_comandos.py CAMINHO_DO_ENLACE

Os valores esperados vêm do texto do ERP, contados aqui à parte, e não do interpretador.
"""
import json, os, pathlib, re, shutil, subprocess, sys, tempfile, threading

LAB = pathlib.Path(__file__).resolve().parent.parent
ENLACE = str(pathlib.Path(sys.argv[1]).resolve())
falhas = total = 0


def conferir(nome, certo, detalhe=""):
    global falhas, total
    total += 1
    if not certo:
        falhas += 1
        print(f"FALHOU {nome}: {str(detalhe)[:600]}")


def rodar(*args, entrada=b"", pasta=LAB):
    p = subprocess.run([ENLACE, *map(str, args)], input=entrada, capture_output=True, cwd=pasta, timeout=120)
    return p.returncode, p.stdout.decode().replace("\r\n", "\n"), p.stderr.decode().replace("\r\n", "\n")


def codigo_sem_textos(fonte):
    return re.sub(r'"(?:[^"\\]|\\.)*"|//[^\n]*', lambda m: " " * len(m[0]), fonte)


modulos = sorted(p.relative_to(LAB).as_posix() for p in (LAB / "app").rglob("*.enlace"))
programas = modulos + sorted(p.relative_to(LAB).as_posix() for p in (LAB / "cenarios").glob("*.enlace"))

# --verificar: nenhum erro, e nada é executado nem gravado
for p in programas:
    codigo, saida, erros = rodar("--verificar", "--biblioteca", p)
    conferir(f"verificar {p}", (codigo, saida, erros) == (0, "Nenhum erro encontrado.\n", ""), (codigo, saida, erros))

# --formatar: o ERP segue o formato oficial
codigo, saida, erros = rodar("--formatar", "--conferir", *programas)
conferir("formato do ERP", codigo == 0 and not saida + erros, saida + erros)

# --analisar: as declarações e os usos de sistema.enlace conferem com o texto
codigo, saida, erros = rodar("--analisar", "--biblioteca", "app/sistema.enlace")
doc = json.loads(saida)
conferir("analisar", codigo == 0 and not doc["diagnosticos"])
fontes = {i: (LAB / a).read_text(encoding="utf-8").replace("\r\n", "\n") for i, a in enumerate(doc["arquivos"])}
conferir("arquivos do sistema", sorted(doc["arquivos"]) == [m for m in modulos if m not in ("app/principal.enlace", "app/servico.enlace", "app/balcao.enlace")], doc["arquivos"])
for classe, molde in (("funcao", r"^(?:privado )?func (\w+)(?:<.*?>)?\((?!.*\) em \w+:$)(?!.* em \w+:$)"), ("metodo", r"^(?:privado )?func (\w+)(?:<.*?>)?\(.* em \w+:$|^    func (\w+)\(.*[^:]$"), ("tipo", r"^(?:privado )?tipo (\w+)")):
    quer = sorted((i, next(filter(None, m.groups()))) for i, f in fontes.items() for m in re.finditer(molde, f, re.M))
    tem = sorted((s["arquivo"], s["nome"]) for s in doc["simbolos"] if s["classe"] == classe)
    conferir(f"declarações: {classe}", quer == tem, set(quer) ^ set(tem))
for arquivo, dono, metodo in (("app/produtos.enlace", "Produtos", "exigir"), ("app/clientes.enlace", "Clientes", "exigir"), ("app/financeiro.enlace", "Financeiro", "receber")):
    i = doc["arquivos"].index(arquivo)
    tipo = next(s["id"] for s in doc["simbolos"] if s["classe"] == "tipo" and s["nome"] == dono)
    alvo = next(s["id"] for s in doc["simbolos"] if s["classe"] == "metodo" and s["nome"] == metodo and s.get("dono") == tipo)
    usos = sum(o["simbolo"] == alvo and o["arquivo"] == i for o in doc["ocorrencias"])
    quer = len(re.findall(rf"\bself\.{metodo}\(", codigo_sem_textos(fontes[i])))
    conferir(f"usos de {dono}.{metodo}", usos == quer, (usos, quer))

# um módulo aberto no editor, com erros e ainda não salvo: aparecem no lugar certo, e o disco não muda
antes = (LAB / "app/produtos.enlace").read_bytes()
aberto = antes.decode().replace("\r\n", "\n").replace("retornar Ok(p.saldo)", "retornar Ok(p.sald)", 1)
linha = aberto[:aberto.index("p.sald)")].count("\n") + 1
coluna = len(aberto.split("\n")[linha - 1].split("sald)")[0].encode())
dados = aberto.encode()
codigo, saida, erros = rodar("--analisar", "--biblioteca", "--abertos", "app/sistema.enlace", entrada=b"%d app/produtos.enlace\n%s\n" % (len(dados), dados))
d = json.loads(saida)
conferir("módulo não salvo", codigo == 1 and [(d["arquivos"][x["arquivo"]], x["inicio"], x["fim"]) for x in d["diagnosticos"]]
         == [("app/produtos.enlace", [linha, coluna], [linha, coluna + 4])], d["diagnosticos"])
conferir("disco intacto", (LAB / "app/produtos.enlace").read_bytes() == antes)

# enquanto se digita: com a última linha pela metade, os nomes do resto continuam conhecidos
metade = (fontes[0] + "\nfunc nova(s: Sistema):\n    s.").encode()
codigo, saida, _ = rodar("--analisar", "--biblioteca", "--abertos", "app/sistema.enlace", entrada=b"%d app/sistema.enlace\n%s\n" % (len(metade), metade))
d2 = json.loads(saida)
perdidos = {(s["classe"], s["nome"]) for s in doc["simbolos"]} - {(s["classe"], s["nome"]) for s in d2["simbolos"]}
conferir("programa pela metade", codigo == 1 and len(d2["diagnosticos"]) == 1 and not perdidos, (len(d2["diagnosticos"]), perdidos))

# executar um módulo diz o que fazer, e um nome errado do ERP vem com o certo
codigo, saida, erros = rodar("app/sistema.enlace")
conferir("módulo sem principal", codigo == 1 and not saida and "este arquivo é um módulo" in erros, (codigo, erros))
errado = fontes[0].replace("self.produtos.movimentar(", "self.produtos.movimentr(", 1).encode()
codigo, saida, _ = rodar("--analisar", "--biblioteca", "--abertos", "app/sistema.enlace", entrada=b"%d app/sistema.enlace\n%s\n" % (len(errado), errado))
conferir("sugestão de método", "Você quis dizer 'movimentar'?" in json.loads(saida)["diagnosticos"][0]["mensagem"], saida[:300])

with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    # o balcão com a pasta e a data na linha de comando, os comandos em um arquivo e acentos nos dois
    shutil.copytree(LAB / "dados/exemplo", temp / "praça")
    pedido = "vender 3 30x2\nreceber 4 9,98 PIX Ação\ngravar\n".encode()
    codigo, saida, erros = rodar("--ler", str(temp / "praça"), "--gravar", str(temp / "praça"), "app/balcao.enlace", str(temp / "praça"), "2027-03-01", entrada=pedido)
    conferir("balcão", codigo == 0 and not erros and "falta receber R$ 0,00" in saida and "Atenção" not in saida, (codigo, saida, erros))
    codigo, saida, erros = rodar("app/balcao.enlace", str(temp / "praça"), "2027-03-01", entrada=b"saldo 1\xff\nsaldo 30\n")
    conferir("balcão com linha estragada", codigo == 0 and "BAL-004" in saida and saida.endswith("saldo do produto 30: 3\n"), (codigo, saida, erros))
    conferir("balcão gravou", "4|2027-03-01|9.98|PIX Ação" in (temp / "praça/pagamentos.txt").read_text(encoding="utf-8"))
    for p in ("app", "cenarios", "dados"):
        shutil.copytree(LAB / p, temp / p)
    (temp / "dados/saida").mkdir(exist_ok=True)
    # formatar uma versão bagunçada devolve o ERP de antes, e ele funciona igual
    for m in modulos:
        fonte = (temp / m).read_text(encoding="utf-8").replace("\r\n", "\n")
        linhas = [re.sub(r"^( +)", lambda r: "\t" * (len(r[1]) // 4), l) for l in fonte.split("\n")]
        (temp / m).write_text("\n\n\n".join(linhas).replace(":= ", ":=  "), encoding="utf-8", newline="\n")
    rodar("--formatar", *modulos, pasta=temp)
    iguais = [m for m in modulos if [l for l in (temp / m).read_text(encoding="utf-8").split("\n") if l.strip()]
              == [l for l in (LAB / m).read_text(encoding="utf-8").replace("\r\n", "\n").split("\n") if l.strip()]]
    conferir("ERP bagunçado e formatado", iguais == modulos, set(modulos) - set(iguais))
    certo, obtido = (rodar("app/principal.enlace", pasta=p) for p in (LAB, temp)) if (LAB / "dados/saida").is_dir() else (None, rodar("app/principal.enlace", pasta=temp))
    conferir("ERP formatado executa", obtido[0] == 0 and "registros gravados" in obtido[1] and (certo is None or certo == obtido), obtido)

    # quem lê a saída vê cada pedido enquanto o programa roda, e interromper não perde o que já saiu
    (temp / "sem_fim.enlace").write_text('importar "app/sistema.enlace" como sis\nfunc principal():\n    var s := sis.novo()\n'
                                         '    sis.imprimir_relatorio(s.relatorio_clientes())\n    enquanto verdadeiro: ceder\n', encoding="utf-8")
    p = subprocess.Popen([ENLACE, "sem_fim.enlace"], stdout=subprocess.PIPE, cwd=temp)
    vigia = threading.Timer(20, p.kill)
    vigia.start()
    primeira = p.stdout.readline().decode().strip()
    rodando = p.poll() is None
    vigia.cancel(); p.kill(); p.wait(); p.stdout.close()
    conferir("saída na hora", primeira == "CLIENTES CADASTRADOS" and rodando, (primeira, rodando))

print("Há falhas." if falhas else f"Comandos certos com o ERP: {total} conferências.")
sys.exit(1 if falhas else 0)
