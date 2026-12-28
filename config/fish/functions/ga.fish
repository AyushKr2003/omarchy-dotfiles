# Create a new worktree and branch from within current git directory.
# Overrides omarchy-fish, which breaks on branch names with a slash.
function ga
    if test -z "$argv[1]"
        echo "Usage: ga [branch name]"
        return 1
    end

    set -l branch $argv[1]
    set -l slug (string replace -a / - -- $branch)
    set -l wt_path ../(basename $PWD)--$slug

    git worktree add -b $branch $wt_path; or return 1
    mise trust $wt_path
    cd $wt_path
end
