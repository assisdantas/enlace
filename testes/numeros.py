"""Confere decimais e datas contra os inteiros exatos e o calendário do Python.

    python testes/numeros.py [-n CONTAS] [-s SEMENTE] [binário]

Cada conta é sorteada, com preferência pelos casos difíceis: 38 dígitos, metades, potências de 2^32
(onde a divisão longa estima errado) e números muito pequenos. O resultado esperado sai das regras
da referência, escritas aqui com frações: arredonda uma vez só, para o maior número de casas que cabe.
"""
import argparse
import os
import random
import subprocess
import sys
import tempfile
from datetime import date, timedelta
from fractions import Fraction
from math import isqrt

MAX = 38
LIMITE = "limite"


def arredondar(x, casas, modo="metade"):
    n = abs(x) * 10 ** casas
    q, r = divmod(n.numerator, n.denominator)
    r = Fraction(r, n.denominator)
    neg = x < 0
    if (modo == "metade" and r * 2 >= 1) or (modo == "par" and (r * 2 > 1 or (r * 2 == 1 and q % 2))) \
            or (modo == "piso" and r and neg) or (modo == "teto" and r and not neg):
        q += 1
    return Fraction(-q if neg else q, 10 ** casas)


def caber(x):
    """x exato para o decimal mais próximo que cabe"""
    inteiros = len(str(abs(x.numerator) // x.denominator)) if abs(x) >= 1 else 0
    if inteiros > MAX:
        return LIMITE
    r = arredondar(x, MAX - inteiros)
    return LIMITE if abs(r) >= 10 ** MAX else r


def texto(x):
    if x == LIMITE:
        return x
    casas = 0
    while (x * 10 ** casas).denominator != 1:
        casas += 1
    n = abs(x * 10 ** casas).numerator
    s = str(n).rjust(casas + 1, "0")
    return ("-" if x < 0 else "") + (s[:-casas] + "." + s[-casas:] if casas else s)


def literal(x):
    s = texto(x)
    return s if "." in s else s + ".0"


def raiz(x):
    # um dígito a mais e o que sobra decidem o arredondamento
    n = x * 10 ** 160
    r = isqrt(n.numerator // n.denominator)
    exata = r * r == n
    f = Fraction(r * 10 + (0 if exata else 1), 10 ** 81)
    casas_do_coeficiente = 0
    while (x * 10 ** casas_do_coeficiente).denominator != 1:
        casas_do_coeficiente += 1
    digitos = len(str((x * 10 ** casas_do_coeficiente).numerator))
    return arredondar(f, min(MAX, (2 * MAX - digitos + casas_do_coeficiente) // 2))


def sortear(rnd):
    tipo = rnd.randrange(8)
    if tipo == 0:
        n = rnd.randrange(10 ** rnd.randint(1, 4))
    elif tipo == 1:
        n = 10 ** rnd.randint(1, MAX) - 1
    elif tipo == 2:
        n = (2 ** (32 * rnd.randint(1, 3)) * rnd.randint(1, 2 ** rnd.randint(1, 30))) + rnd.randint(-1, 1)
    elif tipo == 3:
        n = 2 ** rnd.randint(30, 126) - rnd.randint(0, 2)
    elif tipo == 4:
        n = 5 * 10 ** rnd.randint(0, 20)
    else:
        n = rnd.randrange(10 ** rnd.randint(1, MAX))
    n = min(n, 10 ** MAX - 1)
    x = Fraction(n, 10 ** rnd.choice([0, 1, 2, rnd.randint(0, MAX), MAX]))
    return -x if rnd.random() < 0.4 else x


def data(d):
    return f"data({d.year}, {d.month}, {d.day})"


def montar_data(rnd):
    d = date.fromordinal(rnd.randint(1, date.max.toordinal()))
    if rnd.random() < 0.3:
        d = date(rnd.choice([d.year, 4, 100, 400, 1900, 2000, 2100, 9999]), rnd.choice([1, 2, 12]), rnd.choice([1, 28]))
        d = min(date.max, d + timedelta(days=rnd.randint(0, 3))) if d != date.max else d
    op = rnd.randrange(5)
    if op == 0:
        n = rnd.randint(-800, 800) if rnd.random() < 0.7 else rnd.randint(-4000000, 4000000)
        o = d.toordinal() + n
        return f"somar_dias({data(d)}, {n})", date.fromordinal(o).isoformat() if 1 <= o <= date.max.toordinal() else "calendario"
    if op == 1:
        n = rnd.randint(-50, 50) if rnd.random() < 0.7 else rnd.randint(-130000, 130000)
        m = d.year * 12 + d.month - 1 + n
        if not 12 <= m < 120000:
            return f"somar_meses({data(d)}, {n})", "calendario"
        ultimo = (date(m // 12 + m % 12 // 11, (m + 1) % 12 + 1, 1) - timedelta(days=1)).day if m < 119999 else 31
        return f"somar_meses({data(d)}, {n})", date(m // 12, m % 12 + 1, min(d.day, ultimo)).isoformat()
    if op == 2:
        outra = date.fromordinal(rnd.randint(1, date.max.toordinal()))
        return f"dias_entre({data(d)}, {data(outra)})", str((outra - d).days)
    if op == 3:
        return f"{data(d)}.dia_semana", str(d.isoweekday())
    a, m, dia = rnd.choice([1900, 2000, 2023, 2024, 0, 10000]), rnd.randint(0, 13), rnd.randint(0, 32)
    try:
        quer = date(a, m, dia).isoformat()
    except ValueError:
        quer = "calendario"
    return f"data({a}, {m}, {dia})", quer


def montar(rnd):
    if rnd.random() < 0.15:
        return montar_data(rnd)
    a, b = sortear(rnd), sortear(rnd)
    if rnd.random() < 0.15:
        b = a + Fraction(rnd.randint(-1, 1), 10 ** MAX)
        if caber(b) != b:
            b = a
    la, lb = literal(a), literal(b)
    op = rnd.choice(["+", "-", "*", "*", "/", "/", "/", "%", "<", "==", "raiz", "arredondar", "ajuste", "formatar", "texto"])
    if op in "+-*":
        return f"{la} {op} {lb}", texto(caber(a + b if op == "+" else a - b if op == "-" else a * b))
    if op in "/%":
        if not b:
            return f"{la} {op} {lb}", "zero"
        if op == "/":
            return f"{la} / {lb}", texto(caber(a / b))
        q = abs(a) // abs(b)
        r = abs(a) - q * abs(b)
        return f"{la} % {lb}", texto(-r if a < 0 else r)
    if op == "<":
        return f"{la} < {lb}", "verdadeiro" if a < b else "falso"
    if op == "==":
        return f"{la} == {lb}", "verdadeiro" if a == b else "falso"
    if op == "raiz":
        return f"raiz({literal(abs(a))})", texto(raiz(abs(a)))
    if op == "arredondar":
        casas = rnd.randint(0, 6)
        nome, modo = rnd.choice([("arredondar", "metade"), ("arredondar_par", "par"), ("piso", "piso"), ("teto", "teto"), ("truncar", "truncar")])
        x = a if rnd.random() < 0.5 else Fraction(rnd.randint(-10 ** 9, 10 ** 9) * 10 + 5, 10 ** (casas + 1))
        return f"{nome}({literal(x)}, {casas})", texto(arredondar(x, casas, modo))
    if op == "formatar":
        casas = rnd.randint(0, 5)
        x = arredondar(a, casas)
        inteiros, _, resto = texto(abs(x)).partition(".")
        certo = f"{int(inteiros):,}".replace(",", ".") + ("," + resto.ljust(casas, "0") if casas else "")
        return f"formatar({la}, {casas})", "-" + certo if x < 0 else certo
    if op == "texto":
        return f'decimal_de_texto("{la}")', f"Ok({texto(a)})"
    x = arredondar(a, 2)
    return f"dinheiro({la})", texto(x) if abs(x) < 10 ** 16 else LIMITE


def rodar(binario, contas):
    linhas = ["func dinheiro(x: decimal(18, 2)) -> decimal:", "    retornar x",
              "func mostra(f: Funcao):", "    tentar:", "        imprimir(f())", "    capturar erro:",
              '        se contem(erro, "divisão por zero"):', '            imprimir("zero")',
              '        senaose contem(erro, "limite de decimal") ou contem(erro, "não cabe em decimal(18, 2)"):',
              '            imprimir("limite")',
              '        senaose contem(erro, "não existe o dia") ou contem(erro, "sai dos anos"):',
              '            imprimir("calendario")', "        senao:", "            imprimir(erro)", "func principal():"]
    linhas += [f"    mostra(func(): {c})" for c, _ in contas]
    with tempfile.TemporaryDirectory() as pasta:
        arq = os.path.join(pasta, "contas.enlace")
        with open(arq, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(linhas) + "\n")
        r = subprocess.run([binario, arq], capture_output=True, encoding="utf-8", timeout=120)
    saida = r.stdout.splitlines()
    if r.returncode or len(saida) != len(contas):
        sys.exit(f"o programa terminou com {r.returncode} e {len(saida)} de {len(contas)} linhas\n{r.stderr[:2000]}")
    return [(c, quer, veio) for (c, quer), veio in zip(contas, saida) if quer != veio]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-n", type=int, default=100000)
    ap.add_argument("-s", type=int, default=random.randrange(10 ** 9))
    ap.add_argument("binario", nargs="?", default="enlace.exe" if os.name == "nt" else "./enlace")
    args = ap.parse_args()
    rnd = random.Random(args.s)
    erros = []
    for i in range(0, args.n, 5000):
        erros += rodar(os.path.abspath(args.binario), [montar(rnd) for _ in range(min(5000, args.n - i))])
    for c, quer, veio in erros[:20]:
        print(f"{c}\n  esperado {quer}\n  veio     {veio}")
    print(f"{args.n - len(erros)} de {args.n} contas certas (semente {args.s})")
    sys.exit(bool(erros))


if __name__ == "__main__":
    main()
