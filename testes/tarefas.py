#!/usr/bin/env python3
"""Compara o escalonador de tarefas com um modelo escrito à parte.

Gera programas aleatórios em que tarefas cedem a vez, criam, esperam e cancelam outras, falham, tratam erros e perdem
referências, e confere a saída, os erros relatados e o código de saída com os do modelo.

    python testes/tarefas.py [-n QUANTOS] [-s SEMENTE] [interpretador]
"""
import argparse, os, random, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.stdout.reconfigure(encoding="utf-8")
FUNCOES = 5
CIRCULO = "esta tarefa já é esperada, direta ou indiretamente, pela que ela quer esperar"

# Uma função é uma lista de passos. Todas as tarefas dividem a lista 'ts', de tamanho fixo, pela qual se alcançam.
def gerar(r, funcao, nivel=0):
    passos = []
    for _ in range(r.randint(2, 7)):
        tipo = r.choices(["diz", "ceder", "criar", "descartar", "esperar", "cancelar", "soltar", "falhar", "tentar"],
                         [2, 5, 6 if funcao < FUNCOES - 1 else 0, 2 if funcao < FUNCOES - 1 else 0, 8, 2, 1, 1, 4 if nivel < 2 else 0])[0]
        p = {"tipo": tipo, "lugar": r.randrange(LUGARES), "outra": r.randint(funcao + 1, FUNCOES - 1) if funcao < FUNCOES - 1 else 0}
        if tipo == "tentar":
            p["dentro"], p["captura"] = gerar(r, funcao, nivel + 1), gerar(r, funcao, nivel + 1)
            p["relanca"] = r.random() < 0.3
        passos.append(p)
    return passos
LUGARES = 3

def escrever(passos, linhas, recuo):
    e = "    " * recuo
    for p in passos:
        t, k = p["tipo"], p["lugar"]
        p["linha"] = len(linhas) + 1
        if t == "diz": linhas.append(f'{e}imprimir("{{eu}} diz {p["linha"]}")')
        elif t == "ceder": linhas.append(f"{e}ceder")
        elif t == "criar": linhas.append(f'{e}ts[{k}] = tarefa f{p["outra"]}(ts, "{{eu}}.{p["linha"]}")')
        elif t == "descartar": linhas.append(f'{e}tarefa f{p["outra"]}(ts, "{{eu}}.{p["linha"]}")')
        elif t == "esperar": linhas.append(f'{e}imprimir("{{eu}} recebeu {{esperar(ts[{k}])}}")')
        elif t == "cancelar": linhas.append(f"{e}cancelar(ts[{k}])")
        elif t == "soltar": linhas.append(f"{e}ts[{k}] = nada")
        elif t == "falhar": linhas.append(f"{e}imprimir(1 / 0)")
        else:
            linhas.append(f"{e}tentar:")
            escrever(p["dentro"], linhas, recuo + 1)
            linhas.append(f"{e}capturar erro:")
            linhas.append(f'{e}    imprimir("{{eu}} captura {{erro}}")')
            escrever(p["captura"], linhas, recuo + 1)
            if p["relanca"]: linhas.append(f"{e}    relancar")

def programa(funcoes):
    linhas = []
    for i, f in enumerate(funcoes[1:], 1):
        linhas.append(f"func f{i}(ts: Lista<Tarefa<texto>>, eu: texto) -> texto:")
        linhas.append("    var nada := ts[0]")
        escrever(f, linhas, 1)
        linhas.append('    retornar "fim de {eu}"')
    linhas += ["func vazia() -> texto:", '    retornar "vazia"', "func principal():", '    var eu := "p"', "    var nada := tarefa vazia()",
               "    esperar(nada)", "    var ts: Lista<Tarefa<texto>> = [%s]" % ", ".join(["nada"] * LUGARES)]
    escrever(funcoes[0], linhas, 1)
    return "\n".join(linhas) + "\n"

class Falha(Exception): pass

class Tarefa:
    def __init__(self, nome, linha):
        self.nome, self.linha, self.estado, self.valor, self.corpo = nome, linha, "andamento", None, None
        self.esperando, self.quem_espera, self.observada, self.relatada = None, [], False, False

class Modelo:
    """Cada tarefa é um gerador: 'yield' é o ponto em que ela sai da vez."""
    def __init__(self, funcoes):
        self.f, self.saida, self.erros, self.fila, self.falhas, self.codigo = funcoes, [], [], [], [], 0
        vazia = Tarefa("vazia", 0); vazia.estado, vazia.valor = "concluida", "vazia"
        self.ts = [vazia] * LUGARES
        self.todas = []

    def nova(self, funcao, nome, linha):
        t = Tarefa(nome, linha)
        t.corpo = self.corpo(t, funcao)
        t.nada = None
        self.fila.append(t); self.todas.append(t)
        return t
    def corpo(self, t, funcao):
        t.nada = self.ts[0]
        yield from self.passos(t, self.f[funcao])
        return "fim de " + t.nome
    def passos(self, t, passos):
        for p in passos:
            tipo, k, linha = p["tipo"], p["lugar"], p["linha"]
            if tipo == "diz": self.saida.append(f"{t.nome} diz {linha}")
            elif tipo == "ceder": self.fila.append(t); yield
            elif tipo in ("criar", "descartar"):
                nova = self.nova(p["outra"], f"{t.nome}.{linha}", linha)
                if tipo == "criar": self.ts[k] = nova
            elif tipo == "esperar":
                v = yield from self.esperar(t, self.ts[k], linha)
                self.saida.append(f"{t.nome} recebeu {v}")
            elif tipo == "cancelar":
                if self.ts[k] is t: raise Falha(f"linha {linha}: uma tarefa não pode cancelar ela mesma")
                if self.ts[k].estado == "andamento": self.acabar(self.ts[k], "cancelada", None)
            elif tipo == "soltar": self.ts[k] = t.nada
            elif tipo == "falhar": raise Falha(f"linha {linha}: divisão por zero")
            else:
                try: yield from self.passos(t, p["dentro"])
                except Falha as erro:
                    self.saida.append(f"{t.nome} captura {erro}")
                    yield from self.passos(t, p["captura"])
                    if p["relanca"]: raise erro
    def esperar(self, t, alvo, linha):
        if alvo.estado == "andamento":
            x = alvo
            while x:
                if x is t: raise Falha(f"linha {linha}: " + ("uma tarefa não pode esperar por ela mesma" if alvo is t else CIRCULO))
                x = x.esperando
            t.esperando = alvo
            alvo.quem_espera.append(t)
            yield
        if alvo.estado == "cancelada": raise Falha(f"linha {linha}: a tarefa foi cancelada")
        if alvo.estado == "falhou":
            alvo.observada = True
            raise Falha(str(alvo.valor))
        return alvo.valor
    def acabar(self, t, estado, valor):
        if t.esperando: t.esperando.quem_espera.remove(t); t.esperando = None
        if t in self.fila: self.fila.remove(t)
        t.estado, t.valor = estado, valor
        if estado == "falhou": self.falhas.append(t)
        for e in t.quem_espera: e.esperando = None; self.fila.append(e)
        t.quem_espera = []
    def alcancadas(self):
        """as que alguma variável ou espera ainda alcança"""
        vivas = list(self.ts)
        for t in self.todas + [self.principal]:
            if t.estado == "andamento":
                vivas.append(t.nada)
                if t.esperando: vivas.append(t.esperando)
        # quem acabou de ser liberado da espera ainda tem a referência no argumento
        for t in self.fila:
            quadro = t.corpo
            while quadro is not None and getattr(quadro, "gi_yieldfrom", None) is not None: quadro = quadro.gi_yieldfrom
            if quadro is not None and quadro.gi_frame is not None and "alvo" in quadro.gi_frame.f_locals: vivas.append(quadro.gi_frame.f_locals["alvo"])
        return vivas
    def relatar(self, todas):
        vivas = [] if todas else self.alcancadas()
        for t in self.falhas:
            if t.observada or t.relatada or any(v is t for v in vivas): continue
            t.relatada = True
            self.erros.append(f"erro na tarefa da linha {t.linha}: {t.valor}")
            self.codigo = 1
        self.falhas = [t for t in self.falhas if not (t.observada or t.relatada)]
    def rodar(self):
        p = self.principal = Tarefa("p", 0)
        p.nada = self.ts[0]
        p.corpo = self.passos(p, self.f[0])
        self.fila.append(p)
        while p.estado == "andamento":
            t = self.fila.pop(0)
            try: next(t.corpo)
            except StopIteration as fim:
                if t is p: p.estado = "concluida"
                else: self.acabar(t, "concluida", fim.value)
            except Falha as erro:
                if t is p:
                    self.relatar(True)
                    self.erros.append(f"erro: {erro}")
                    self.codigo = 1
                    return
                self.acabar(t, "falhou", str(erro))
            if p.estado == "andamento": self.relatar(False)
        self.relatar(True)

def main():
    a = argparse.ArgumentParser()
    a.add_argument("-n", type=int, default=1500)
    a.add_argument("-s", type=int, default=random.randrange(10**6))
    a.add_argument("interpretador", nargs="?", default="./enlace")
    a = a.parse_args()
    binario = os.path.abspath(a.interpretador)
    conta = dict(falha=0, circulo=0, cancelada=0, relato=0)
    with tempfile.TemporaryDirectory() as pasta:
        def um(i):
            r = random.Random(f"{a.s}/{i}")
            funcoes = [gerar(r, k) for k in range(FUNCOES)]
            fonte = programa(funcoes)
            m = Modelo(funcoes); m.rodar()
            nome = os.path.join(pasta, f"{i}.enlace")
            with open(nome, "w", encoding="utf-8", newline="\n") as f: f.write(fonte)
            p = subprocess.run([binario, nome], capture_output=True, encoding="utf-8", timeout=60)
            os.remove(nome)
            return i, fonte, m, p
        with ThreadPoolExecutor(os.cpu_count() or 2) as grupo:
            for i, fonte, m, p in grupo.map(um, range(a.n)):
                saiu = (p.stdout.splitlines(), p.stderr.splitlines(), p.returncode)
                devia = (m.saida, m.erros, m.codigo)
                texto = "\n".join(m.saida + m.erros)
                conta["falha"] += "divisão por zero" in texto; conta["circulo"] += "esperada, direta" in texto or "ela mesma" in texto
                conta["cancelada"] += "foi cancelada" in texto; conta["relato"] += "erro na tarefa" in texto
                if saiu != devia:
                    print(fonte)
                    for oque, x, y in zip(("saída", "erros", "código"), saiu, devia):
                        if x != y: print(f"{oque}:\n  interpretador {x}\n  modelo        {y}")
                    sys.exit(f"programa {i} da semente {a.s} difere do modelo")
    print(f"{a.n} programas iguais ao modelo (semente {a.s}): {conta['falha']} com falhas, {conta['circulo']} com espera circular, "
          f"{conta['cancelada']} com espera por cancelada, {conta['relato']} com falha relatada")

main()
