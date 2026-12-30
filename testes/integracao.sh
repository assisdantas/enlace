#!/usr/bin/env bash
# Compila a biblioteca e roda os exemplos de examples/integracao/, que precisam dar todos o mesmo resultado.
#
#   testes/integracao.sh [-p] [opções do compilador...]
#
# FPC diz onde está o Free Pascal: no Windows, a pasta dele tem um gcc antigo e não pode entrar no PATH.
# -p: exige o Free Pascal; sem ele, os exemplos em Pascal são pulados se não houver 'fpc'. Não há compilador do Delphi aqui: o
# exemplo dele é compilado pelo Free Pascal, em modo Delphi, sem as linhas que só existem no Delphi.
cd "$(dirname "$0")/.." || exit 2
exige_pascal=; [ "${1:-}" = -p ] && { exige_pascal=1; shift; }
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
case "$(uname -s)" in
    Darwin) lib=libenlace.dylib; modo="-shared -fPIC" ;;
    Linux) lib=libenlace.so; modo="-shared -fPIC" ;;
    *) lib=enlace.dll; modo="-shared -static-libgcc" ;;
esac
cp examples/integracao/* "$temp/"
falhas=0
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 $modo -fvisibility=hidden -DENLACE_BIBLIOTECA -o "$temp/$lib" src/*.c "$@" || exit 2
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -Isrc -o "$temp/exemplo_c.exe" examples/integracao/exemplo.c "$temp/$lib" "$@" || exit 2
# o cabeçalho também serve para C++
mais="${CXX:-g++}"
if command -v "$mais" > /dev/null; then
    printf '#include "enlace_api.h"\nint main() { return enlace_versao()[0] ? 0 : 1; }\n' > "$temp/mais.cpp"
    "$mais" -Wall -Wextra -Werror -Isrc -o "$temp/mais.exe" "$temp/mais.cpp" "$temp/$lib" "$@" || exit 2
fi
# só o que está no cabeçalho é visível
if [ "$lib" = libenlace.so ]; then
    diff <(nm -D --defined-only "$temp/$lib" | awk '{print $3}' | grep -v '^_' | sort) <(grep -o '\benlace_[a-z_]*(' src/enlace_api.h | tr -d '(' | sort -u) || falhas=1
fi
raiz="$PWD"; cd "$temp" || exit 2
export LD_LIBRARY_PATH="$temp" DYLD_LIBRARY_PATH="$temp"
conferir() {   # nome, comando...
    nome=$1; shift
    if "$@" 2>&1 | tr -d '\r' | diff "$esperado" -; then echo "ok $nome"; else echo "FALHOU $nome"; falhas=1; fi
}
esperado="$raiz/testes/esperado/integracao.txt"
if [ -f mais.exe ]; then ./mais.exe && echo "ok C++" || falhas=1; else echo "pulado: C++, sem compilador"; fi
conferir C ./exemplo_c.exe
# o primeiro exemplo do guia
bloco() { tr -d '\r' < "$raiz/INTEGRACAO.md" | awk -v t="\`\`\`$1" '$0 == t { dentro = 1; next } dentro && /^```/ { exit } dentro'; }
bloco enlace > desconto.enlace; bloco c > guia.c; bloco saida > guia.txt
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -I"$raiz/src" -o guia.exe guia.c "$lib" "$@" && [ "$(./guia.exe | tr -d '\r')" = "$(cat guia.txt)" ] && echo "ok guia" || { echo "FALHOU guia"; falhas=1; }
py="$(command -v python3 || command -v python)"
bits="$(echo __SIZEOF_POINTER__ | "${CC:-gcc}" "$@" -E -P - | tr -dc 0-9)"
if [ "$("$py" -c 'import struct; print(struct.calcsize("P"))' | tr -d '\r')" = "$bits" ]; then conferir Python "$py" exemplo.py
else echo "pulado: Python, que não é de $((bits * 8)) bits"; fi
if command -v "${FPC:-fpc}" > /dev/null; then
    pascal() { "${FPC:-fpc}" $FPC_OPCOES -Fl. "$1" > fpc.txt 2>&1 || { cat fpc.txt; falhas=1; }; }
    pascal exemplo_lazarus.lpr; conferir Lazarus ./exemplo_lazarus
    sed -e 's/Winapi.Windows, System.SysUtils/SysUtils/; s/SetConsoleOutputCP/SetMultiByteConversionCodePage/' -e 's/^{$APPTYPE.*/{$MODE DELPHI}{$H+}{$IFDEF UNIX}{$LINKLIB c}{$ENDIF}/' exemplo_delphi.dpr > exemplo_delphi_fpc.dpr
    sed -i.antes 's/^program exemplo_delphi;/program exemplo_delphi_fpc;/' exemplo_delphi_fpc.dpr
    pascal exemplo_delphi_fpc.dpr; conferir "Delphi (pelo Free Pascal)" ./exemplo_delphi_fpc
elif [ "$exige_pascal" ]; then echo "FALHOU: falta o Free Pascal"; falhas=1
else echo "pulado: Lazarus e Delphi, sem 'fpc'"; fi
exit "$falhas"
