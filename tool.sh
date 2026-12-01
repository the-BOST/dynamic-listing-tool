# dynamic-listing-tool : a sourcer dans ~/.zshrc ou ~/.bashrc (optionnel, a la place de l'alias tool)
#
#   source /path/to/dynamic-listing-tool/tool.sh
#
# Sans ce fichier, "tool" lance la commande choisie dans un sous-shell. Avec, la
# commande est lancee dans le shell courant (donc cd / export persistent), et
# les alias des commandes ajoutees dans la liste sont charges.
# Le binaire se compile avec : make  (dans ce dossier)

if [ -n "$ZSH_VERSION" ]; then
    eval 'TOOL_DIR="${${(%):-%x}:A:h}"'
else
    TOOL_DIR="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
fi

unalias tool 2>/dev/null

# alias des commandes qui ont une "commande a executer"
eval "$("$TOOL_DIR/dynamic-listing-tool" --aliases 2>/dev/null)"

function tool {
    local bin="$TOOL_DIR/dynamic-listing-tool" out cmd
    out="$(mktemp)" || return
    "$bin" --out "$out" "$@"
    cmd="$(<"$out")"
    rm -f "$out"
    # ajouts / modifs faits dans la liste
    eval "$("$bin" --aliases 2>/dev/null)"
    [[ -n "${cmd//[[:space:]]/}" ]] || return 0

    # la commande choisie est lancee directement, dans le shell courant
    printf '\e[0;1;38;5;196m%s\e[0m\n' "$cmd"
    if [ -n "$ZSH_VERSION" ]; then print -s -- "$cmd"; else history -s -- "$cmd"; fi
    eval "$cmd"
}

# Tab dans le shell : tool <Tab> complete avec les noms
if [ -n "$ZSH_VERSION" ]; then
    # (f) : un nom par ligne, les noms peuvent contenir des espaces
    eval '_tool_complete() { compadd -- ${(f)"$("$TOOL_DIR/dynamic-listing-tool" --names 2>/dev/null)"}; }'
    (( $+functions[compdef] )) && compdef _tool_complete tool
else
    function _tool_complete {
        COMPREPLY=($(compgen -W "$("$TOOL_DIR/dynamic-listing-tool" --names 2>/dev/null)" \
                             -- "${COMP_WORDS[COMP_CWORD]}"))
    }
    complete -F _tool_complete tool
fi
