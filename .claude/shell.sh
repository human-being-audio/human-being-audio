# Read before every shell command an agent runs in this repo (.claude/settings.json), in zsh or bash. $1 is the top of
# the checkout: CLAUDE_PROJECT_DIR is set for the hook alone.

# zsh drops a whole command when one glob in it matches nothing (--include=*.h). Pass the glob on, as bash does.
[ -z "${ZSH_VERSION:-}" ] || setopt NO_NOMATCH

# A `cd` lasts into the next command, so `cd products/x` is often said from inside another folder. When there is no such
# folder here, look from the top of this checkout, which for a subagent in its own worktree is not $1.
function cd {
    local top
    if [ $# = 1 ] && [ ! -d "$1" ]; then
        case $1 in
            [!/.~+-]*)
                top=$(command git rev-parse --show-toplevel 2>/dev/null)
                [ -z "$top" ] || [ ! -d "$top/$1" ] || set -- "$top/$1"
                ;;
        esac
    fi
    builtin cd "$@"
}

# clang-format 22 and timeout, last on PATH: only for a machine that has neither.
case ":$PATH:" in
    *":$1/.claude/bin:"*) ;;
    *) export PATH="$PATH:$1/.claude/bin" ;;
esac

# macOS's extended expressions have no \b, \s, \d or \w: `git grep -E '\bword\b'` finds nothing and says so with
# no error. Perl's have them all, so -E asks for those. Options end at one that takes a value: in `-e -DEBUG` and
# `-eDEBUG` the E is the pattern's.
function git {
    if [ "${1:-}" != grep ]; then
        command git "$@"
        return
    fi
    shift
    local given flags value count=$# state=option
    while [ "$count" -gt 0 ]; do
        given=$1
        shift
        count=$((count - 1))
        case $state:$given in
            value:*) state=option ;;
            option:--) state=paths ;;
            option:--extended-regexp) given=--perl-regexp ;;
            option:--*) ;;
            option:-*)
                flags=${given%%[efmABCO]*}
                value=${given#"$flags"}
                case $flags in *E*) given="${flags%%E*}P${flags#*E}$value" ;; esac
                case $value in [efmABC]) state=value ;; esac
                ;;
        esac
        set -- "$@" "$given"
    done
    command git grep "$@"
}
