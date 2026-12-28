# Create a Herdr Dev Square layout with editor, diff watch, terminal, and opencode
# Usage: hds
function hds
    if test -n "$argv[1]"
        echo "Usage: hds"
        return 1
    end
    if test -z "$HERDR_PANE_ID"
        echo "You must start herdr to use hds."
        return 1
    end

    set -l missing
    command -q hunk; or set -a missing hunk
    command -q opencode; or set -a missing opencode
    if test (count $missing) -gt 0
        echo "hds needs $missing. Install Hunk from Install > CLI > Hunk and OpenCode from Install > AI > CLI > OpenCode."
        return 1
    end

    set -l current_dir (pwd)

    set -l editor_pane $HERDR_PANE_ID

    _herdr_tab_rename (basename $current_dir)

    set -l terminal_pane (_herdr_split $editor_pane down 0.5 $current_dir)
    set -l diff_pane (_herdr_split $editor_pane right 0.5 $current_dir)
    set -l opencode_pane (_herdr_split $terminal_pane right 0.5 $current_dir)

    herdr pane run $editor_pane "nvim ." >/dev/null
    herdr pane run $diff_pane "hunk diff --watch" >/dev/null
    herdr pane run $opencode_pane "opencode" >/dev/null
end
