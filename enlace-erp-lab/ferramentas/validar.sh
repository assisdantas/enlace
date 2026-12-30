#!/usr/bin/env bash
# Compila o interpretador, confere o executor, os comandos para editores e o ERP dentro do Python, e roda os testes do ERP Lab.
#   ferramentas/validar.sh [opções de validar.py]      ex.: -n 80   --so regressao
# CC e OPCOES trocam o compilador e as opções de compilação.
cd "$(dirname "$0")/../.." || exit 2
CC="${CC:-gcc}"
case "$(uname)" in Linux|Darwin) bibliotecas=-lm ;; *) bibliotecas= ;; esac
temp="$(mktemp -d)"; trap 'rm -rf "$temp"' EXIT
# shellcheck disable=SC2086
"$CC" -std=c11 -Wall -Wextra -Werror ${OPCOES:--O2} -o "$temp/enlace.exe" src/*.c $bibliotecas || exit 2
export ERPLAB_COMPILADOR="$("$CC" --version | head -n 1) ${OPCOES:--O2}"
PY="$(command -v python3 || command -v python)"
"$PY" enlace-erp-lab/ferramentas/validar.py "$temp/enlace.exe" --autoteste || exit 2
"$PY" enlace-erp-lab/ferramentas/conferir_comandos.py "$temp/enlace.exe" || exit 1
case "${OPCOES:-}" in
    *fsanitize=address*) echo "Biblioteca: pulada, porque o AddressSanitizer não funciona dentro do Python" ;;
    *)
        case "$(uname)" in Linux|Darwin) opcoes_dll="-fPIC" ;; *) opcoes_dll="-static-libgcc" ;; esac
        # shellcheck disable=SC2086
        "$CC" -std=c11 -Wall -Wextra -Werror ${OPCOES:--O2} -shared $opcoes_dll -fvisibility=hidden -DENLACE_BIBLIOTECA -o "$temp/enlace.dll" src/*.c $bibliotecas || exit 2
        "$PY" enlace-erp-lab/ferramentas/conferir_biblioteca.py "$temp/enlace.dll" "$temp/enlace.exe" || exit 1 ;;
esac
"$PY" enlace-erp-lab/ferramentas/validar.py "$temp/enlace.exe" "$@"
