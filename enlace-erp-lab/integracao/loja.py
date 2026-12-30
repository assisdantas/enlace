"""Uma loja em Python, com as vendas em SQLite, que usa as regras do ERP em Enlace.

    python integracao/loja.py PASTA

ENLACE_BIBLIOTECA diz onde está a biblioteca (veja EXECUCAO.md). A loja cuida do banco e da fila de vendas. Estoque, descontos, contas e
gravação são do ERP, que só mexe em PASTA. Nada das regras está repetido aqui.
"""
import pathlib
import shutil
import sqlite3
import sys
from datetime import date
from decimal import Decimal

LAB = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAB.parent / "examples/integracao"))
from enlace import Enlace, ErroDeRegra

HOJE = date(2027, 3, 1)
FILA = [   # cliente, desconto, itens como [produto, quantidade]
    (1, "7.80", [[10, 3]]),
    (2, "0", [[20, 40], [30, 1]]),
    (3, "0", [[10, 99]]),        # mais do que há no estoque
    (1, "100", [[20, 2]]),       # desconto acima do permitido
    (9, "0", [[20, 1]]),         # cliente que não existe
]


def abrir_banco():
    banco = sqlite3.connect(":memory:")
    banco.execute("create table vendas (id integer primary key, cliente int, desconto text, situacao text, conta int, total text, motivo text)")
    banco.execute("create table itens (venda int, produto int, quantidade int)")
    for cliente, desconto, itens in FILA:
        venda = banco.execute("insert into vendas (cliente, desconto, situacao) values (?, ?, 'nova')", (cliente, desconto)).lastrowid
        banco.executemany("insert into itens values (?, ?, ?)", [(venda, *i) for i in itens])
    return banco


def processar(banco, regras, erp):
    for venda, cliente, desconto in banco.execute("select id, cliente, desconto from vendas where situacao = 'nova' order by id").fetchall():
        itens = [list(i) for i in banco.execute("select produto, quantidade from itens where venda = ? order by rowid", (venda,))]
        r = regras.chamar("vender", erp, cliente, HOJE, itens, Decimal(desconto))
        if r.nome == "Ok":
            banco.execute("update vendas set situacao = 'faturada', conta = ?, total = ? where id = ?", (r.conteudo.conta, str(r.conteudo.total), venda))
        else:
            banco.execute("update vendas set situacao = 'recusada', motivo = ? where id = ?", (r.conteudo, venda))


def principal(pasta):
    pasta = pathlib.Path(pasta)
    for arquivo in (LAB / "dados/exemplo").glob("*.txt"):
        shutil.copy(arquivo, pasta)
    with Enlace(LAB / "app/servico.enlace", memoria_mb=64, segundos=10, ler=[pasta], gravar=[pasta]) as regras:
        aberto = regras.guardar("abrir", str(pasta))
        if aberto.nome == "Erro":
            sys.exit(aberto.campo("conteudo").ler())
        erp = aberto.campo("conteudo")   # fica no Enlace: a loja só o devolve a cada chamada
        banco = abrir_banco()
        processar(banco, regras, erp)
        for linha in banco.execute("select id, situacao, coalesce('conta ' || conta || ', R$ ' || total, motivo) from vendas order by id"):
            print("Venda {}: {} ({})".format(*linha))
        for conta, total in banco.execute("select conta, total from vendas where situacao = 'faturada' order by id limit 1").fetchall():
            print("Falta receber:", regras.chamar("receber", erp, conta, HOJE, Decimal(total) - 100, "PIX 1").conteudo)
        print("Café no estoque:", regras.chamar("saldo", erp, 10).conteudo)
        print("\n".join(regras.chamar("balancete", erp, HOJE)))
        print("Registros gravados:", regras.chamar("gravar", erp, str(pasta)).conteudo)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.stdout.reconfigure(encoding="utf-8")
    try:
        principal(sys.argv[1])
    except ErroDeRegra as falha:
        sys.exit(f"Erro nas regras: {falha}")
