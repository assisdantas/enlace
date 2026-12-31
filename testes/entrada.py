#!/usr/bin/env python3
# Confere argumentos() e ler_linha() com acentos: pela linha de comando, por redirecionamento e digitados em um terminal de verdade
# (o console do Windows, ou um pseudoterminal no Linux e no macOS).   Uso: testes/entrada.py [caminho/do/enlace]
import os, pathlib, random, subprocess, sys, tempfile

sys.stdout.reconfigure(encoding='utf-8')   # o console do Windows pode não ser UTF-8
WINDOWS = os.name == 'nt'
PROGRAMA = '''func principal():
    para cada a em argumentos(): imprimir("arg [{a}] {tamanho(a)}")
    imprimir("pronto")
    enquanto verdadeiro:
        tentar:
            combinar ler_linha():
                caso Algo(linha): imprimir("linha [{linha}] {tamanho(linha)}")
                caso Nada: parar
        capturar erro: imprimir(erro)
    imprimir("fim", ler_linha())
'''
RUIM = "linha 6: ler_linha(): a linha não é um texto em UTF-8"
LINHAS = ['ação', '', 'José da Conceição, 1.234,56', 'ÀÉÎÕÜ çñ', 'привет 日本語', 'com 😀 no meio', '  espaços  ', 'x' * 700 + 'é']


def esperado(args, linhas, ruins=()):
    r = [f'arg [{a}] {len(a)}' for a in args] + ['pronto']
    r += [RUIM if i in ruins else f'linha [{l}] {len(l)}' for i, l in enumerate(linhas)]
    return '\n'.join(r + ['fim Nada']) + '\n'


def digitar_no_console(enlace, arquivo, saida, linhas):
    """Roda em um processo com console próprio e escondido: põe as teclas na fila dele e executa o programa."""
    import ctypes
    from ctypes import wintypes as w

    class Tecla(ctypes.Structure):
        _fields_ = [('tipo', w.WORD), ('sobra', w.WORD), ('baixa', w.BOOL), ('vezes', w.WORD), ('codigo', w.WORD), ('fisico', w.WORD),
                    ('letra', w.WCHAR), ('controle', w.DWORD)]
    k = ctypes.WinDLL('kernel32', use_last_error=True)
    k.CreateFileW.restype = w.HANDLE
    k.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    k.WriteConsoleInputW.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD)]
    console = k.CreateFileW('CONIN$', 0xC0000000, 3, None, 3, 0, None)
    with open('CONIN$', 'r+b', buffering=0) as teclado, open(saida, 'wb') as s:
        p = subprocess.Popen([enlace, arquivo], stdin=teclado, stdout=s, stderr=s)
        for linha in linhas + ['\x1a']:
            unidades = (linha + '\r').encode('utf-16-le')
            for i in range(0, len(unidades), 2):
                letra = unidades[i:i + 2].decode('utf-16-le', 'surrogatepass')
                for baixa in (1, 0):
                    t, n = Tecla(tipo=1, baixa=baixa, vezes=1, codigo=13 if letra == '\r' else 0, letra=letra), w.DWORD()
                    if not k.WriteConsoleInputW(console, ctypes.byref(t), 1, ctypes.byref(n)):
                        raise ctypes.WinError(ctypes.get_last_error())
        sys.exit(p.wait(30))


def no_terminal(enlace, arquivo, linhas, pasta):
    if WINDOWS:
        saida = pasta / 'saida.txt'
        escondido = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=0)
        r = subprocess.run([sys.executable, '-X', 'utf8', __file__, '--console', enlace, arquivo, str(saida), *linhas],
                           creationflags=subprocess.CREATE_NEW_CONSOLE, startupinfo=escondido, timeout=60)
        return r.returncode, saida.read_bytes()
    import pty, termios
    mestre, terminal = pty.openpty()
    modos = termios.tcgetattr(terminal)
    modos[3] &= ~termios.ECHO   # ninguém lê o eco
    termios.tcsetattr(terminal, termios.TCSANOW, modos)
    p = subprocess.Popen([enlace, arquivo], stdin=terminal, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    os.close(terminal)
    saida = p.stdout.readline()   # 'pronto': o programa já espera, e cada linha é digitada depois da resposta à anterior
    for linha in linhas:
        os.write(mestre, linha.encode() + b'\n')
        saida += p.stdout.readline()
    os.write(mestre, b'\x04')   # Ctrl+D
    resto, _ = p.communicate(timeout=30)
    os.close(mestre)
    return p.returncode, saida + resto


def main():
    enlace = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else './enlace')
    if WINDOWS and not enlace.endswith('.exe'): enlace += '.exe'
    falhas = conferidos = 0

    def conferir(nome, codigo, obtido, quer):
        nonlocal falhas, conferidos
        conferidos += 1
        obtido = obtido.decode('utf-8', 'backslashreplace').replace('\r\n', '\n')
        if codigo or obtido != quer:
            falhas += 1
            print(f'FALHOU {nome}: código {codigo}\n  esperado {quer!r}\n  obtido   {obtido!r}')

    def rodar(nome, args, entrada, quer):
        r = subprocess.run([enlace, arquivo, *args], input=entrada, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
        conferir(nome, r.returncode, r.stdout, quer)
    with tempfile.TemporaryDirectory() as t:
        pasta = pathlib.Path(t)
        arquivo = str(pasta / 'programa ação.enlace')
        pathlib.Path(arquivo).write_text(PROGRAMA, encoding='utf-8')
        args = ['ação', 'a b', '', '*.enlace', '--tempo', '1', '--', 'a"b\\', 'C:\\pasta\\', 'привет 😀', '%PATH%', '$HOME']
        rodar('argumentos', args, b'', esperado(args, []))
        for quebra in ('\n', '\r\n'):
            texto = quebra.join(LINHAS).encode()
            rodar(f'redirecionada, quebra {quebra!r}, sem quebra no fim', [], texto, esperado([], LINHAS))
            rodar(f'redirecionada, quebra {quebra!r}', [], texto + quebra.encode(), esperado([], LINHAS))
        rodar('marca invisível no começo', [], b'\xef\xbb\xbf1\n\xef\xbb\xbf2\n', esperado([], ['1', '\ufeff2']))
        rodar('fora de UTF-8 e com zero', [], 'ok\nação\na\0b\nfim'.encode('latin-1'), esperado([], ['ok', '', '', 'fim'], {1, 2}))
        rodar('linha de 3 MB', [], ('é' * 1500000).encode(), esperado([], ['é' * 1500000]))
        rodar('Ctrl+Z fora do console é uma letra', [], b'\x1a\nb', esperado([], ['\x1a', 'b']))
        sorteio = random.Random(76)
        for k in range(20):
            letras = 'aé ç"{}\\😀日\t%*'
            args = [''.join(sorteio.choice(letras) for _ in range(sorteio.randrange(8))) for _ in range(5)]
            linhas = [''.join(sorteio.choice(letras) for _ in range(sorteio.randrange(600))) for _ in range(5)]
            rodar(f'sorteio {k}', args, '\n'.join(linhas + ['']).encode(), esperado(args, linhas))
        conferir('digitada no terminal', *no_terminal(enlace, arquivo, LINHAS, pasta), esperado([], LINHAS))
    print(f'{conferidos} conferências de entrada, {falhas} falha(s)')
    return falhas > 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['--console']: digitar_no_console(*sys.argv[2:5], sys.argv[5:])
    sys.exit(main())
