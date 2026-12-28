# Omarchy bash parity (default/bash/envs + env-bootstrap) not covered by omarchy-fish

# Open URLs from terminal programs (like gh) detached from the terminal
set -q BROWSER; or set -gx BROWSER omarchy-launch-browser

# Mirror /etc/profile.d/locale.sh for SSH/herdr sessions that skip login setup
if not set -q LANG; or test -z "$LANG"
    if test -r /etc/locale.conf
        for line in (string match -r '^[A-Z_]+=.*' < /etc/locale.conf)
            set -l kv (string split -m 1 = -- $line)
            set -gx $kv[1] (string trim -c '"\'' -- $kv[2])
        end
    end
    set -q LANG; or set -gx LANG C.UTF-8
end

# User-level tool paths, appended so system binaries keep precedence
for dir in $HOME/.local/share/mise/shims $HOME/.local/bin
    contains -- $dir $PATH; or set -gx PATH $PATH $dir
end

# Omarchy's account wrappers (claude, codex, grok) must come before the real
# tools, or account switches are ignored. Watching PATH keeps them first after
# mise, fish_add_path and config.fish have each rearranged it.
function _omarchy_agent_accounts_first --on-variable PATH
    set -l dir $HOME/.local/state/omarchy/agent-accounts/bin
    test -d $dir; or return
    # mise finds what was added by hand by comparing PATH with the original it
    # saved. Leave the wrappers out of that copy, or moving them breaks the match
    # and sends hand-added directories to the end of PATH.
    if contains -- $dir $__MISE_ORIG_PATH
        set -gx __MISE_ORIG_PATH (string match -v -- $dir $__MISE_ORIG_PATH)
    end
    test "$PATH[1]" = $dir; and return
    set -gx PATH $dir (string match -v -- $dir $PATH)
end
_omarchy_agent_accounts_first
