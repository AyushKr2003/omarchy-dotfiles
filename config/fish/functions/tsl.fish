# Create a multi-pane swarm layout with the same command started in each pane (great for AI)
# Usage: tsl <pane_count> <command>
# Overrides omarchy-fish, which drops everything after the command's first word.
function tsl
    if not string match -qr '^[1-9][0-9]*$' -- "$argv[1]"; or test -z "$argv[2]"
        echo "Usage: tsl <pane_count> <command>"
        return 1
    end

    if not tmux display-message -p -t $TMUX_PANE &>/dev/null
        echo "You must start tmux to use tsl."
        return 1
    end

    set -l count $argv[1]
    # One argument is a ready command line; several are escaped and joined
    set -l cmd $argv[2]
    if test (count $argv) -gt 2
        set cmd (string escape -- $argv[2..] | string join ' ')
    end
    set -l current_dir (pwd)
    set -l panes $TMUX_PANE

    tmux rename-window -t $TMUX_PANE (basename $current_dir)

    while test (count $panes) -lt $count
        set -l new_pane (tmux split-window -h -t $panes[-1] -c $current_dir -P -F '#{pane_id}')
        or return 1
        set -a panes $new_pane
        tmux select-layout -t $panes[1] tiled
    end

    for pane in $panes
        tmux send-keys -t $pane "$cmd" C-m
    end

    tmux select-pane -t $panes[1]
end
