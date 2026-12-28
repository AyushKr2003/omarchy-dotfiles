# Rename the current herdr tab and record the name, so the directory hook in
# conf.d/herdr.fish knows it wasn't typed by the user and may replace it later.
function _herdr_tab_rename --description 'Rename the current herdr tab'
    set -l state_home $XDG_STATE_HOME
    test -n "$state_home"; or set state_home $HOME/.local/state
    set -l tabs $state_home/omarchy/herdr/tabs
    mkdir -p $tabs
    printf '%s\n' "$argv[1]" >$tabs/$HERDR_TAB_ID
    herdr tab rename $HERDR_TAB_ID "$argv[1]" >/dev/null
end
