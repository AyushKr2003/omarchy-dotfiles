# Remove worktree and branch from within active worktree directory.
# Overrides omarchy-fish, which guesses the branch from the folder name.
function gd
    gum confirm "Remove worktree and branch?"; or return

    set -l cwd $PWD
    set -l worktree (basename $cwd)
    set -l root (string replace -r -- '--.*' '' $worktree)

    # Protect against accidentally nuking a non-worktree directory
    test "$root" != "$worktree"; or return

    set -l branch (git branch --show-current 2>/dev/null)
    cd ../$root; or return 1
    git worktree remove $cwd --force; or return 1
    if test -n "$branch"
        git branch -D $branch
    end
end
