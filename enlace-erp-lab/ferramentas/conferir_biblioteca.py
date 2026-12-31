"""Usa o ERP dentro do Python, pela biblioteca do Enlace, e compara com o interpretador e com contas feitas aqui.

    python conferir_biblioteca.py CAMINHO_DA_BIBLIOTECA CAMINHO_DO_ENLACE [SEMENTE]
"""
import os, pathlib, random, shutil, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from datetime import date
from decimal import Decimal

LAB = pathlib.Path(__file__).resolve().parent.parent
os.environ["ENLACE_BIBLIOTECA"] = str(pathlib.Path(sys.argv[1]).resolve())
ENLACE = str(pathlib.Path(sys.argv[2]).resolve())
SEMENTE = int(sys.argv[3]) if len(sys.argv) > 3 else int(time.time())
sys.path[:0] = [str(LAB.parent / "examples/integracao"), str(LAB / "integracao")]
sys.stdout.reconfigure(encoding="utf-8")
from enlace import Caso, Enlace, ErroDeRegra

HOJE = date(2027, 3, 1)
PRECOS = {10: Decimal("130.00"), 20: Decimal("10.05"), 30: Decimal("4.99")}
falhas = total = 0


def conferir(nome, certo, detalhe=""):
    global falhas, total
    total += 1
    if not certo:
        falhas += 1
        print(f"FALHOU {nome}: {str(detalhe)[:900]}")


def abrir(pasta, base=None, **opcoes):
    opcoes = {"memoria_mb": 64, "segundos": 20, "ler": [pasta], "gravar": [pasta], **opcoes}
    regras = Enlace(LAB / "app/servico.enlace", **opcoes)
    aberto = regras.guardar("abrir", str(base or pasta))
    return regras, aberto.campo("conteudo"), aberto.nome


def nova_base(raiz, nome):
    pasta = raiz / nome
    shutil.copytree(LAB / "dados/exemplo", pasta)
    return pasta


def arquivos(pasta):
    return {p.name: p.read_bytes() for p in pathlib.Path(pasta).iterdir()}


def sortear(pasta, semente):
    """Vendas e recebimentos ao acaso, com o estoque e as contas refeitos aqui. Devolve o primeiro engano, ou None."""
    s = random.Random(semente)
    regras, erp, _ = abrir(pasta)
    with regras:
        estoque, contas, caixa = {10: 16, 20: 58, 30: 5}, {2: Decimal("477.80")}, Decimal("490.00")
        for volta in range(120):
            if s.random() < 0.65 or not contas:
                itens = [[p, s.randint(1, 6)] for p in s.sample([10, 20, 30], s.randint(1, 3))]
                bruto = sum(PRECOS[p] * q for p, q in itens)
                desconto = (bruto * s.randint(0, 9) / 100).quantize(Decimal("0.01"))
                r = regras.chamar("vender", erp, s.randint(1, 3), HOJE, itens, desconto)
                pode = all(estoque[p] >= q for p, q in itens)
                if (r.nome == "Ok") != pode:
                    return volta, itens, estoque, r
                if pode:
                    if r.conteudo.total != bruto - desconto or r.conteudo.vencimento != date(2027, 3, 31):
                        return volta, r, bruto, desconto
                    for p, q in itens:
                        estoque[p] -= q
                    contas[r.conteudo.conta] = r.conteudo.total
            else:
                conta = s.choice(list(contas))
                valor = Decimal(s.randint(1, int(contas[conta] * 130))) / 100
                r = regras.chamar("receber", erp, conta, HOJE, valor, f"c{volta}")
                if (r.nome == "Ok") != (valor <= contas[conta]):
                    return volta, valor, contas[conta], r
                if r.nome == "Ok":
                    contas[conta] -= valor
                    caixa += valor
                    if r.conteudo != contas[conta]:
                        return volta, r, contas[conta]
                    if not contas[conta]:
                        del contas[conta]
            if volta % 20 == 0:   # um pedido errado de quem chama não estraga nada
                try:
                    regras.chamar("receber", erp, 2, HOJE, 1, "inteiro onde é decimal")
                    return volta, "aceitou inteiro no lugar de decimal"
                except ErroDeRegra as f:
                    if f.codigo != 2:
                        return volta, f
        tem = {p: regras.chamar("saldo", erp, p).conteudo for p in estoque}
        if tem != estoque:
            return "saldos", tem, estoque
        linhas = regras.chamar("balancete", erp, HOJE)
        moeda = lambda v: "R$ " + f"{v:,.2f}".translate(str.maketrans(",.", ".,"))
        for rotulo, valor in (("Caixa", caixa), ("Contas a receber", sum(contas.values())), ("Estoque", sum(PRECOS[p] * q for p, q in estoque.items()))):
            if not any(rotulo in l and l.endswith(" " + moeda(valor)) for l in linhas):
                return rotulo, moeda(valor), linhas
        if regras.chamar("gravar", erp, str(pasta)).nome != "Ok":
            return "não gravou"
        outra, igual, _ = abrir(pasta)
        with outra:
            if outra.chamar("balancete", igual, HOJE) != linhas:
                return "a base gravada é diferente"
    return None


with tempfile.TemporaryDirectory() as raiz:
    raiz = pathlib.Path(raiz).resolve()

    # a loja: os valores foram calculados à mão
    (raiz / "loja").mkdir()
    p = subprocess.run([sys.executable, str(LAB / "integracao/loja.py"), str(raiz / "loja")], capture_output=True, timeout=60)
    quer = (LAB / "integracao/loja.txt").read_text(encoding="utf-8")
    conferir("loja", p.returncode == 0 and p.stdout.decode().replace("\r\n", "\n") == quer, (p.stdout + p.stderr).decode())

    # a demonstração, pelo interpretador e pela biblioteca, com as mesmas permissões
    textos = []
    for modo in ("interpretador", "biblioteca"):
        pasta = raiz / modo
        nova_base(pasta / "dados", "exemplo")
        (pasta / "dados/saida").mkdir()
        os.chdir(pasta)
        if modo == "interpretador":
            p = subprocess.run([ENLACE, "--ler", "dados", "--gravar", "dados/saida", str(LAB / "app/principal.enlace")], capture_output=True, timeout=60)
            textos.append((p.stdout.decode().replace("\r\n", "\n"), p.stderr))
        else:
            with Enlace(LAB / "app/principal.enlace", ler=["dados"], gravar=["dados/saida"]) as regras:
                regras.chamar("principal")
                textos.append((regras.saida, b""))
    os.chdir(LAB)
    conferir("demonstração igual", textos[0] == textos[1] and "registros gravados" in textos[0][0], textos)
    conferir("arquivos iguais", arquivos(raiz / "interpretador/dados/saida") == arquivos(raiz / "biblioteca/dados/saida"))

    # sem autorização, o ERP devolve Erro, e nenhum arquivo muda
    pasta = nova_base(raiz, "fechada")
    antes = arquivos(pasta)
    regras, motivo, nome = abrir(pasta, ler=[], gravar=[])
    conferir("sem autorização", nome == "Erro" and "ARQ-001" in motivo.ler() and "sem permissão" in motivo.ler())
    regras.fechar()
    regras, erp, nome = abrir(pasta, gravar=[])
    r = regras.chamar("gravar", erp, str(pasta))
    conferir("só leitura", nome == "Ok" and r.nome == "Erro" and "sem permissão para gravar" in r.conteudo and arquivos(pasta) == antes, r)

    # os lotes usam tarefas, que terminam dentro da chamada: o pedido 4 está aberto, o 1 já foi faturado e o 99 não existe
    r = regras.chamar("faturar", erp, [4, 1, 99], HOJE, 1)
    conferir("lotes", r.feitos == 1 and [p[:15] for p in r.problemas] == ["lote 2: PED-012", "lote 3: PED-001"], r)
    conferir("baixa do lote", regras.chamar("saldo", erp, 30).conteudo == 4)

    # um valor de outro tipo, mesmo no fundo de uma lista, é recusado antes de a regra começar
    linhas = regras.chamar("balancete", erp, HOJE)
    for nome, itens in (("texto na lista", [[10, 1], [20, "1"]]), ("decimal na lista", [[10, Decimal(1)]]), ("lista rasa", [10, 1])):
        try:
            conferir(nome, False, regras.chamar("vender", erp, 1, HOJE, itens, Decimal(0)))
        except ErroDeRegra as f:
            conferir(nome, f.codigo == 2 and "itens" in str(f), f)
    conferir("nada mudou", regras.chamar("balancete", erp, HOJE) == linhas)

    # uma regra que não termina é interrompida, sem gravar nada, e outra instância continua
    laco = f'''importar "{(LAB / "app/servico.enlace").as_posix()}" como serv
func repetir(pasta: texto):
    combinar serv.abrir(pasta):
        caso Ok(s):
            enquanto verdadeiro: serv.vender(s, 1, data(2027, 3, 1), [[10, 99]], 0.0)
        caso Erro(m): imprimir(m)
'''
    codigo, inicio = None, time.perf_counter()
    with Enlace(texto=laco, segundos=1, ler=[LAB, pasta], gravar=[pasta]) as sem_fim:
        try:
            sem_fim.chamar("repetir", str(pasta))
        except ErroDeRegra as f:
            codigo = f.codigo
    conferir("limite de tempo", codigo == 3 and 0.9 < time.perf_counter() - inicio < 10 and arquivos(pasta) == antes, codigo)
    conferir("depois do tempo", regras.chamar("saldo", erp, 10).conteudo == 16)

    # um valor guardado não serve em outra instância nem depois de fechar
    outra, _, _ = abrir(pasta)
    for nome, quem in (("outra instância", outra), ("instância fechada", regras)):
        if nome == "instância fechada":
            regras.fechar()
        try:
            quem.chamar("saldo", erp, 10)
            conferir(nome, False, "aceitou")
        except ValueError:
            conferir(nome, True)
    outra.fechar()

    # o menor limite em que o ERP abre e faz uma volta do que é repetido abaixo
    def volta(regras, erp):
        regras.chamar("saldo", erp, 10)
        regras.guardar("balancete", erp, HOJE)
        regras.chamar("vender", erp, 1, HOJE, [[10, 99]], Decimal(0))

    for menor in range(1, 65):
        try:
            regras, erp, _ = abrir(pasta, memoria_mb=menor)
            with regras:
                volta(regras, erp)
            break
        except ErroDeRegra:
            pass

    # passar do limite encerra só aquela instância, e o que já estava gravado continua valendo
    regras, erp, _ = abrir(pasta, memoria_mb=menor)
    codigo = None
    try:
        for k in range(2000):
            regras.chamar("receber", erp, 2, HOJE, Decimal("0.01"), f"{k}" + "x" * 3000)
    except ErroDeRegra as f:
        codigo = f.codigo
    conferir("limite de memória", codigo == 3 and arquivos(pasta) == antes, codigo)
    regras.fechar()
    regras, erp, nome = abrir(pasta)
    conferir("depois do limite", nome == "Ok" and regras.chamar("saldo", erp, 20).conteudo == 58)

    # chamar muitas vezes não acumula memória: sobra menos de 1 MB nesta instância
    regras.fechar()
    regras, erp, _ = abrir(pasta, memoria_mb=menor)
    inicio = time.perf_counter()
    try:
        for k in range(4000):
            volta(regras, erp)
        conferir("sem acumular", regras.chamar("saldo", erp, 10).conteudo == 16)
    except ErroDeRegra as f:
        conferir("sem acumular", False, (k, f))
    por_chamada = (time.perf_counter() - inicio) / 12000 * 1e6
    regras.fechar()

    # sorteios em várias threads, cada uma com a sua instância
    pastas = [nova_base(raiz, f"sorteio{k}") for k in range(24)]
    with ThreadPoolExecutor(4) as ex:
        for k, engano in enumerate(ex.map(sortear, pastas, range(SEMENTE, SEMENTE + 24))):
            conferir(f"sorteio {SEMENTE + k}", engano is None, engano)

print("Há falhas." if falhas else f"Biblioteca certa com o ERP: {total} conferências, {por_chamada:.0f} µs por chamada, {menor} MB (semente {SEMENTE}).")
sys.exit(1 if falhas else 0)
