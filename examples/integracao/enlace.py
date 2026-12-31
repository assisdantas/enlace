"""A biblioteca do Enlace em Python, sem instalar nada além dela.

    with Enlace("regras.enlace", memoria_mb=64, segundos=5) as regras:
        regras.chamar("preco_medio", Decimal("100"), 8)

Os valores são convertidos nos dois sentidos: int, Decimal, bool, str, date, list e None. Um 'tipo' do programa é montado com
novo() e chega como Tipo; Algo, Nada, Ok e Erro são Caso. Um erro na regra levanta ErroDeRegra, e a próxima chamada funciona.

chamar() devolve uma cópia. Para um valor grande ou que as regras alteram, guardar() devolve o próprio valor, que fica no Enlace e
pode ser passado às chamadas seguintes.
"""
import ctypes
import os
import sys
from ctypes import POINTER, c_char_p, c_int, c_int64, c_void_p
from datetime import date
from decimal import Decimal

LER, GRAVAR = 1, 2
PRIVADO = 6
NULO, INTEIRO, DECIMAL, BOOLEANO, DATA, TEXTO, LISTA, TIPO, CASO, OUTRO = range(10)


class ErroDeRegra(Exception):
    """codigo: 1 erro no programa, 2 pedido inválido, 3 passou de um limite, 4 a instância terminou, 5 o valor não tem endereço,
    6 o tipo é privado, 7 faltou memória."""

    def __init__(self, codigo, mensagem):
        super().__init__(mensagem)
        self.codigo = codigo


class Tipo:
    """Um valor de um 'tipo' do programa, com os campos como atributos. _endereco: o que novo() aceita, ou None se o tipo é privado."""

    def __init__(self, endereco, campos, nome=None):
        self.__dict__.update(campos)
        self._endereco, self._campos = endereco, campos
        self._nome = nome or endereco.rpartition(".")[2]

    def __repr__(self):
        return f"{self._nome}({', '.join(f'{k}={v!r}' for k, v in self._campos.items())})"


class Caso:
    """Algo, Nada, Ok ou Erro."""

    def __init__(self, nome, conteudo=None):
        self.nome, self.conteudo = nome, conteudo

    def __repr__(self):
        return self.nome if self.nome == "Nada" else f"{self.nome}({self.conteudo!r})"


class Valor:
    """Um valor que ficou no Enlace, devolvido por guardar(). Só serve na instância que o criou."""

    def __init__(self, regras, alca):
        self._regras, self._alca = regras, alca

    def ler(self):
        """Uma cópia do que ele é agora."""
        return self._regras._para_python(self._regras._minha(self))

    def campo(self, nome):
        """O próprio campo, ou o conteúdo de Algo, Ok e Erro com o nome 'conteudo'. None se não existir."""
        r, v = self._regras, self._regras._minha(self)
        dentro = _b.enlace_conteudo(v) if _b.enlace_tipo(v) == CASO and nome == "conteudo" else _b.enlace_campo(v, nome.encode())
        return Valor(r, dentro) if dentro else None

    @property
    def nome(self):
        """O nome do 'tipo', sem apelido, ou Algo, Nada, Ok e Erro."""
        return _b.enlace_nome(self._regras._minha(self)).decode()

    @property
    def endereco(self):
        """O que novo() aceita para criar outro valor do mesmo 'tipo', como "vendas.p.Produto". Se não houver, ErroDeRegra diz por quê."""
        return self._regras._endereco(self._regras._minha(self))

    def __del__(self):   # o Python pode chegar aqui em outra thread: quem solta é a próxima chamada
        self._regras._soltos.append(self._alca)


def _abrir_biblioteca():
    nome = {"win32": "enlace.dll", "darwin": "libenlace.dylib"}.get(sys.platform, "libenlace.so")
    caminho = os.environ.get("ENLACE_BIBLIOTECA") or os.path.join(os.path.dirname(os.path.abspath(__file__)), nome)
    b = ctypes.CDLL(caminho)
    funcoes = {
        "versao": (c_char_p,), "criar": (c_void_p,), "destruir": (None, c_void_p),
        "limitar": (c_int, c_void_p, c_int64, c_int64), "autorizar": (c_int, c_void_p, c_char_p, c_int),
        "carregar_arquivo": (c_int, c_void_p, c_char_p), "carregar_texto": (c_int, c_void_p, c_char_p, c_char_p),
        "chamar": (c_int, c_void_p, c_char_p, POINTER(c_void_p), c_int, POINTER(c_void_p)),
        "erro": (c_char_p, c_void_p), "saida": (c_char_p, c_void_p), "encerrada": (c_int, c_void_p),
        "novo_inteiro": (c_void_p, c_void_p, c_int64), "novo_booleano": (c_void_p, c_void_p, c_int),
        "novo_decimal": (c_void_p, c_void_p, c_char_p), "novo_data": (c_void_p, c_void_p, c_char_p),
        "novo_texto": (c_void_p, c_void_p, c_char_p), "novo_lista": (c_void_p, c_void_p), "adicionar": (c_int, c_void_p, c_void_p),
        "novo_tipo": (c_void_p, c_void_p, c_char_p, POINTER(c_void_p), c_int), "novo_caso": (c_void_p, c_void_p, c_char_p, c_void_p),
        "tipo": (c_int, c_void_p), "inteiro": (c_int64, c_void_p), "booleano": (c_int, c_void_p), "texto": (c_char_p, c_void_p),
        "nome": (c_char_p, c_void_p), "endereco": (c_int, c_void_p, POINTER(c_char_p)), "tamanho": (c_int, c_void_p), "nome_do_campo": (c_char_p, c_void_p, c_int),
        "item": (c_void_p, c_void_p, c_int), "campo": (c_void_p, c_void_p, c_char_p), "conteudo": (c_void_p, c_void_p),
        "soltar": (None, c_void_p),
    }
    for nome, (devolve, *recebe) in funcoes.items():
        f = getattr(b, "enlace_" + nome)
        f.restype, f.argtypes = devolve, recebe
    return b


_b = _abrir_biblioteca()


class Enlace:
    def __init__(self, arquivo=None, *, texto=None, memoria_mb=0, segundos=0, ler=(), gravar=()):
        self._soltos = []
        self._i = _b.enlace_criar()
        if not self._i:
            raise MemoryError
        try:
            self._conferir(_b.enlace_limitar(self._i, memoria_mb, segundos))
            for pastas, acesso in ((ler, LER), (gravar, GRAVAR)):
                for pasta in pastas:
                    self._conferir(_b.enlace_autorizar(self._i, os.fspath(pasta).encode(), acesso))
            if texto is None:
                self._conferir(_b.enlace_carregar_arquivo(self._i, os.fspath(arquivo).encode()))
            else:
                self._conferir(_b.enlace_carregar_texto(self._i, os.fspath(arquivo or "").encode(), texto.encode()))
        except BaseException:
            self.fechar()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.fechar()

    def fechar(self):
        i, self._i = self._i, None
        _b.enlace_destruir(i)

    def novo(self, nome, *campos):
        """Um valor de um 'tipo' do programa, com os campos na ordem da declaração, para ser passado a chamar(). O de um módulo é
        "apelido.Nome", com quantos apelidos forem precisos."""
        return Tipo(nome, dict(enumerate(campos)))   # só a ordem importa: os nomes são do programa

    def chamar(self, funcao, *argumentos):
        """Executa uma função do programa e devolve o resultado convertido."""
        return self._chamar(funcao, argumentos, self._para_python, True)

    def guardar(self, funcao, *argumentos):
        """Executa uma função do programa e devolve o resultado como Valor, sem copiar."""
        return self._chamar(funcao, argumentos, lambda v: Valor(self, v), False)

    def _chamar(self, funcao, argumentos, converter, soltar):
        while self._soltos:
            _b.enlace_soltar(self._soltos.pop())
        feitos, resultado, meus = [], c_void_p(), []
        try:
            for a in argumentos:
                if isinstance(a, Valor):
                    feitos.append(self._minha(a))
                else:
                    feitos.append(self._para_enlace(a))
                    meus.append(feitos[-1])
            self._conferir(_b.enlace_chamar(self._i, funcao.encode(), (c_void_p * len(feitos))(*feitos), len(feitos), ctypes.byref(resultado)))
            return converter(resultado.value)
        finally:
            for v in meus + [resultado.value] * soltar:
                _b.enlace_soltar(v)

    def _minha(self, valor):
        if valor._regras is not self or not self._i:
            raise ValueError("o valor é de outra instância, ou de uma já fechada")
        return valor._alca

    @property
    def saida(self):
        """O que a última chamada escreveu com 'imprimir'."""
        return _b.enlace_saida(self._i).decode()

    def _conferir(self, codigo):
        if codigo:
            raise ErroDeRegra(codigo, _b.enlace_erro(self._i).decode())

    def _endereco(self, v):
        texto = c_char_p()
        self._conferir(_b.enlace_endereco(v, ctypes.byref(texto)))
        return texto.value.decode()

    def _novo(self, valor):
        if not valor:
            raise ErroDeRegra(4 if _b.enlace_encerrada(self._i) else 2, _b.enlace_erro(self._i).decode())
        return valor

    def _para_enlace(self, x):
        i = self._i
        if isinstance(x, bool):
            return self._novo(_b.enlace_novo_booleano(i, x))
        if isinstance(x, int):
            if not -2**63 <= x < 2**63:
                raise OverflowError(f"{x} não cabe em um inteiro do Enlace")
            return self._novo(_b.enlace_novo_inteiro(i, x))
        if isinstance(x, Decimal):
            return self._novo(_b.enlace_novo_decimal(i, format(x, "f").encode()))
        if isinstance(x, str):
            if "\0" in x:
                raise ValueError("um texto do Enlace não pode ter o caractere zero")
            return self._novo(_b.enlace_novo_texto(i, x.encode()))
        if type(x) is date:
            return self._novo(_b.enlace_novo_data(i, x.isoformat().encode()))
        if isinstance(x, (list, tuple)):
            lista = self._novo(_b.enlace_novo_lista(i))
            try:
                for item in x:
                    v = self._para_enlace(item)
                    try:
                        self._conferir(_b.enlace_adicionar(lista, v))
                    finally:
                        _b.enlace_soltar(v)
                return lista
            except BaseException:
                _b.enlace_soltar(lista)
                raise
        if isinstance(x, (Tipo, Caso)):
            dentro = list(x._campos.values()) if isinstance(x, Tipo) else [] if x.nome == "Nada" else [x.conteudo]
            feitos = []
            try:
                for d in dentro:
                    feitos.append(self._para_enlace(d))
                if isinstance(x, Caso):
                    return self._novo(_b.enlace_novo_caso(i, x.nome.encode(), feitos[0] if feitos else None))
                if x._endereco is None:
                    raise ErroDeRegra(PRIVADO, f"o tipo '{x._nome}' é privado: use guardar() para devolver o próprio valor")
                return self._novo(_b.enlace_novo_tipo(i, x._endereco.encode(), (c_void_p * len(feitos))(*feitos), len(feitos)))
            finally:
                for v in feitos:
                    _b.enlace_soltar(v)
        # float fica de fora de propósito: 0.1 não é exato, e dinheiro não pode depender disso
        raise TypeError(f"{type(x).__name__} não tem um equivalente no Enlace; números com casas são Decimal")

    def _de_dentro(self, valor):
        try:
            return self._para_python(self._novo(valor))
        finally:
            _b.enlace_soltar(valor)

    def _para_python(self, v):
        tipo = _b.enlace_tipo(v)
        if tipo == INTEIRO:
            return _b.enlace_inteiro(v)
        if tipo == BOOLEANO:
            return bool(_b.enlace_booleano(v))
        if tipo == LISTA:
            return [self._de_dentro(_b.enlace_item(v, k)) for k in range(_b.enlace_tamanho(v))]
        if tipo == TIPO:
            nomes = [_b.enlace_nome_do_campo(v, k) for k in range(_b.enlace_tamanho(v))]
            try:
                endereco = self._endereco(v)
            except ErroDeRegra as erro:
                if erro.codigo != PRIVADO:
                    raise
                endereco = None   # pode ser lido, mas não criado de novo
            return Tipo(endereco, {n.decode(): self._de_dentro(_b.enlace_campo(v, n)) for n in nomes}, _b.enlace_nome(v).decode())
        if tipo == CASO:
            nome = _b.enlace_nome(v).decode()
            return Caso(nome) if nome == "Nada" else Caso(nome, self._de_dentro(_b.enlace_conteudo(v)))
        if tipo == NULO:
            return None
        texto = _b.enlace_texto(v).decode()
        return Decimal(texto) if tipo == DECIMAL else date.fromisoformat(texto) if tipo == DATA else texto


def versao():
    return _b.enlace_versao().decode()
