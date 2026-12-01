# help : meme TUI dynamique que "tool", mais sur help.db (liste perso).
#   source /path/to/dynamic-listing-tool/help.sh
# Jumeau de tool.sh : la commande choisie est lancee dans le shell courant
# (cd / export persistent), completion Tab sur les noms. Le binaire est partage.

if [ -n "$ZSH_VERSION" ]; then
    eval 'HELP_DIR="${${(%):-%x}:A:h}"'
else
    HELP_DIR="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
fi
HELP_DB="${HELP_DB:-$HOME/.help.db}"
HELP_ART="${HELP_ART:-$HELP_DIR/art.txt}"
HELP_COLOR="${HELP_COLOR:-129}"                                # violet (defaut tool = 196 rouge)

unalias help 2>/dev/null

# alias des entrees de help.db qui ont une "commande a executer"
eval "$(TOOL_DB="$HELP_DB" "$HELP_DIR/dynamic-listing-tool" --aliases 2>/dev/null)"

function help {
    local bin="$HELP_DIR/dynamic-listing-tool" out cmd
    out="$(mktemp)" || return
    TOOL_DB="$HELP_DB" TOOL_ART="$HELP_ART" TOOL_COLOR="$HELP_COLOR" "$bin" --out "$out" "$@"
    cmd="$(<"$out")"
    rm -f "$out"
    eval "$(TOOL_DB="$HELP_DB" "$bin" --aliases 2>/dev/null)"
    [[ -n "${cmd//[[:space:]]/}" ]] || return 0

    printf '\e[0;1;38;5;196m%s\e[0m\n' "$cmd"
    if [ -n "$ZSH_VERSION" ]; then print -s -- "$cmd"; else history -s -- "$cmd"; fi
    eval "$cmd"
}

if [ -n "$ZSH_VERSION" ]; then
    eval '_help_complete() { compadd -- ${(f)"$(TOOL_DB="$HELP_DB" "$HELP_DIR/dynamic-listing-tool" --names 2>/dev/null)"}; }'
    (( $+functions[compdef] )) && compdef _help_complete help
else
    function _help_complete {
        COMPREPLY=($(compgen -W "$(TOOL_DB="$HELP_DB" "$HELP_DIR/dynamic-listing-tool" --names 2>/dev/null)" \
                             -- "${COMP_WORDS[COMP_CWORD]}"))
    }
    complete -F _help_complete help
fi
