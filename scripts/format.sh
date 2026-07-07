#!/usr/bin/env bash
set -euo pipefail

CLANG_FORMAT="${CLANG_FORMAT:-clang-format}"

if ! command -v "$CLANG_FORMAT" >/dev/null 2>&1; then
    if command -v xcrun >/dev/null 2>&1 && xcrun --find clang-format >/dev/null 2>&1; then
        CLANG_FORMAT="$(xcrun --find clang-format)"
    else
        echo "clang-format not found. Install LLVM or Xcode Command Line Tools first." >&2
        exit 1
    fi
fi

mode="${1:-format}"

case "$mode" in
    format|--format)
        check_only=false
        ;;
    check|--check)
        check_only=true
        ;;
    *)
        echo "Usage: $0 [format|check]" >&2
        exit 2
        ;;
esac

while IFS= read -r -d '' file; do
    if [ "$check_only" = true ]; then
        "$CLANG_FORMAT" --dry-run -Werror "$file"
    else
        "$CLANG_FORMAT" -i "$file"
    fi
done < <(find include src tests \
    -type f \( \
        -name '*.c' -o \
        -name '*.cc' -o \
        -name '*.cpp' -o \
        -name '*.cxx' -o \
        -name '*.h' -o \
        -name '*.hh' -o \
        -name '*.hpp' -o \
        -name '*.hxx' \
    \) -print0)
