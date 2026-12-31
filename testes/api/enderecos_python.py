"""Todo tipo que não é privado sai do Enlace para o Python e volta (testes/integracao.sh)."""
import sys
from pathlib import Path

from enlace import Enlace, ErroDeRegra

sys.stdout.reconfigure(encoding="utf-8")


def booleano(b):
    return "verdadeiro" if b else "falso"


with Enlace(Path(__file__).parent / "enderecos" / "programa.enlace") as regras:
    for criar, receber in regras.chamar("tipos"):
        valor = regras.guardar(criar)
        copia = valor.ler()
        assert repr(copia).startswith(valor.nome + "(") and copia._endereco == valor.endereco
        outro = regras.novo(valor.endereco, *copia._campos.values())
        # montado pelo endereço, e pela cópia que chegou
        voltou = regras.chamar(receber, outro) and regras.chamar(receber, copia)
        print(f"{valor.nome}: {valor.endereco}, voltou {booleano(voltou)}")
    segredo = regras.guardar("vendas.p.segredo")
    print(f"{segredo.nome}: {segredo.ler().n}, {regras.chamar('m.prod.abrir', segredo)}")
    for pedido in (lambda: segredo.endereco, lambda: regras.guardar("tipos").endereco, lambda: regras.chamar("vendas.p.Interno")):
        try:
            print(pedido())
        except ErroDeRegra as erro:
            print(f"{erro.codigo}: {erro}")
    try:
        regras.chamar("m.prod.abrir", segredo.ler())
        print("FALHOU: a cópia de um tipo privado voltou")
    except ErroDeRegra as erro:
        assert erro.codigo == 6
