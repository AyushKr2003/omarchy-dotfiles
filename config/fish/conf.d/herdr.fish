# herdr parity with Omarchy's bash (default/bash/fns/herdr and envs)

# A herdr server started over SSH has no WAYLAND_DISPLAY, so its panes can't
# read the desktop clipboard. Inherit it from the live graphical session.
if test "$HERDR_ENV" = 1; and test -z "$WAYLAND_DISPLAY"
    set -l display (systemctl --user show-environment 2>/dev/null | string replace -rf '^WAYLAND_DISPLAY=' '')
    set -l runtime $XDG_RUNTIME_DIR
    test -n "$runtime"; or set runtime /run/user/(id -u)
    if test -n "$display"; and test -S "$runtime/$display"
        set -gx WAYLAND_DISPLAY $display
    end
end

# Name the herdr tab after the working directory. A tab the user named is left
# alone: only herdr's default number, or the last automatic name, is replaced.
if status is-interactive; and test -n "$HERDR_TAB_ID"
    function _herdr_tab_name --on-event fish_prompt
        test "$PWD" = "$_herdr_tab_dir"; and return
        set -g _herdr_tab_dir $PWD
        set -g _herdr_tab_seq (math "0$_herdr_tab_seq + 1")

        set -l state_home $XDG_STATE_HOME
        test -n "$state_home"; or set state_home $HOME/.local/state
        set -l state $state_home/omarchy/herdr/tabs/$HERDR_TAB_ID
        set -l seq $fish_pid:$_herdr_tab_seq
        mkdir -p (path dirname $state)
        printf '%s\n' $seq >$state.seq

        # In the background, so herdr never delays the prompt. The sequence
        # check drops a rename that a newer directory change has overtaken.
        bash -c '
            state=$1 seq=$2 name=${3##*/}
            exec 9>>"$state.lock"
            flock -x 9
            [[ $(<"$state.seq") == "$seq" ]] || exit 0
            label=$(herdr tab get "$HERDR_TAB_ID" | jq -r .result.tab.label)
            if [[ $label =~ ^[0-9]+$ || $label == "$(cat "$state" 2>/dev/null)" ]]; then
                echo "${name:-/}" >"$state"
                herdr tab rename "$HERDR_TAB_ID" "${name:-/}"
            fi
        ' herdr-tab-name $state $seq $PWD </dev/null >/dev/null 2>&1 &
        disown $last_pid 2>/dev/null
    end
end
