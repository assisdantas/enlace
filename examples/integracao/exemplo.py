"""Executa as regras de regras.enlace em um programa em Python. A biblioteca (enlace.dll, libenlace.so ou libenlace.dylib) fica nesta
pasta, ou onde a variável ENLACE_BIBLIOTECA disser."""
import sys
from datetime import date
from decimal import Decimal
from pathlib import Path

from enlace import Enlace, ErroDeRegra

sys.stdout.reconfigure(encoding="utf-8")


def cobrar(regras, cliente, itens):
    venda = regras.novo("Venda", cliente, [regras.novo("Item", *i) for i in itens], date(2026, 12, 30))
    resultado = regras.chamar("cobrar", venda)
    if resultado.nome == "Ok":
        print(f"Cobrar de {cliente}: {resultado.conteudo.total}, até {resultado.conteudo.vencimento}")
    else:
        print(f"Recusada: {resultado.conteudo}")


def preco_medio(regras, total, quantidade):
    try:
        print(f"Preço médio: {regras.chamar('preco_medio', total, quantidade)}")
    except ErroDeRegra as erro:
        print(f"Erro na regra: {erro}")


with Enlace(Path(__file__).with_name("regras.enlace"), memoria_mb=64, segundos=5) as regras:
    cobrar(regras, "Ana", [("cadeira", 4, Decimal("189.90")), ("mesa", 1, Decimal("640.40"))])
    cobrar(regras, "Rui", [])
    preco_medio(regras, Decimal(100), 0)
    preco_medio(regras, Decimal(100), 8)
