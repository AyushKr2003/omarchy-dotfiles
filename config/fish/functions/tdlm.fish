# Create multiple tdl windows with one per subdirectory in the current directory
# Usage: tdlm <c|cx|codex|other_ai> [<second_ai>]
# Overrides omarchy-fish, which sends every project to the same window.
function tdlm
    if test -z "$argv[1]"; or test (count $argv) -gt 2
        echo "Usage: tdlm <c|cx|codex|other_ai> [<second_ai>]"
        return 1
    end

    if not tmux display-message -p -t $TMUX_PANE &>/dev/null
        echo "You must start tmux to use tdlm."
        return 1
    end

    set -l base_dir (pwd)
    set -l first true
    set -l tdl_command "tdl "(string escape -- $argv | string join ' ')

    # tmux disallows dots and colons in session names
    tmux rename-session (basename $base_dir | tr '.:' '--')

    for dir in $base_dir/*/
        set -l dirpath (string replace -r '/$' '' -- $dir)

        if test $first = true
            # Reuse the current window for the first project
            tmux send-keys -t $TMUX_PANE "cd "(string escape -- $dirpath)" && $tdl_command" C-m
            set first false
        else
            set -l pane_id (tmux new-window -c $dirpath -P -F '#{pane_id}')
            tmux send-keys -t $pane_id "$tdl_command" C-m
        end
    end
end
